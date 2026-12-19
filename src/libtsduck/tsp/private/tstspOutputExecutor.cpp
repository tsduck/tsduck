//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspOutputExecutor.h"
#include "tstspCore.h"


//----------------------------------------------------------------------------
// Constructors and destructors.
//----------------------------------------------------------------------------

ts::tsp::OutputExecutor::OutputExecutor(const std::shared_ptr<tsp::Core>& core,
                                        const TSProcessorArgs& tsp_options,
                                        const PluginEventHandlerRegistry& handlers,
                                        const PluginOptions& plugin_options,
                                        const ThreadAttributes& attributes) :

    PluginExecutor(core, tsp_options, handlers, PluginType::OUTPUT, plugin_options, attributes),
    _output(dynamic_cast<OutputPlugin*>(PluginThread::plugin()))
{
    if (_tsp_options.log_plugin_index) {
        // Make sure that plugins display their index. Output plugin is always last.
        setLogName(UString::Format(u"%s[%d]", pluginName(), _tsp_options.plugins.size() + 1));
    }
}

ts::tsp::OutputExecutor::~OutputExecutor()
{
    waitForTermination();
}


//----------------------------------------------------------------------------
// Implementation of TSP: return the packet index in the chain.
//----------------------------------------------------------------------------

size_t ts::tsp::OutputExecutor::pluginIndex() const
{
    // An input plugin is always last.
    return pluginCount() - 1;
}


//----------------------------------------------------------------------------
// Output plugin thread
//----------------------------------------------------------------------------

void ts::tsp::OutputExecutor::main()
{
    debug(u"output thread started");

    PacketCounter output_packets = 0;
    bool aborted = false;
    bool restarted = false;

    do {
        // Wait for packets to output
        size_t pkt_first = 0;
        size_t pkt_cnt = 0;
        bool input_end = false;
        bool timeout = false;
        waitWork(1, pkt_first, pkt_cnt, _tsp_bitrate, _tsp_bitrate_confidence, input_end, aborted, timeout);

        // We ignore the returned "aborted" which comes from the "next"
        // processor in the chain, here the input thread. For the
        // output thread, aborted means was interrupted by user.
        aborted = _tsp_aborting;

        // Process restart requests.
        if (!processPendingRestart(restarted)) {
            timeout = true; // restart error
        }

        // In case of abort on timeout, notify previous and next plugin, then exit.
        if (timeout) {
            // Do not transmit bitrate or input end to next (since next is input processor).
            passPackets(0, 0, BitRateConfidence::LOW, false, true);
            aborted = true;
            break;
        }

        // Exit thread if no more packet to process
        if ((pkt_cnt == 0 && input_end) || aborted) {
            break;
        }

        // Check if "joint termination" agreed on a last packet to output
        const PacketCounter jt_limit = _core->totalPacketsBeforeJointTermination();
        if (totalPacketsInThread() + pkt_cnt > jt_limit) {
            pkt_cnt = totalPacketsInThread() > jt_limit ? 0 : size_t (jt_limit - totalPacketsInThread());
            aborted = true;
        }

        // Output the packets. Output may be segmented if dropped packets
        // (ie. starting with a zero byte) are in the middle of the buffer.
        TSPacket* pkt = _buffer->base() + pkt_first;
        TSPacketMetadata* data = _metadata->base() + pkt_first;
        size_t pkt_remain = pkt_cnt;

        // Stop immediately if the plugin entered the stalled state during send(): our packets
        // were dropped and passed to the next plugin, they may be already reused.
        while (!aborted && !_stalled && pkt_remain > 0) {

            // Skip dropped packets
            size_t drop_cnt = 0;
            while (drop_cnt < pkt_remain && pkt[drop_cnt].b[0] == 0) {
                drop_cnt++;
            }

            pkt += drop_cnt;
            data += drop_cnt;
            pkt_remain -= drop_cnt;
            addNonPluginPackets(drop_cnt);

            // Find last non-dropped packet
            size_t out_cnt = 0;
            while (out_cnt < pkt_remain && pkt[out_cnt].b[0] != 0) {
                out_cnt++;
            }

            // Output contiguous ranges of non-dropped packets with respect to --max-output-packets.
            while (!aborted && out_cnt > 0) {
                const size_t out_subcnt = std::min(out_cnt, _tsp_options.max_output_pkt);
                if (_suspended) {
                    // Don't output packet when the plugin is suspended.
                    addNonPluginPackets(out_subcnt);
                }
                else if (!_output->send(pkt, data, out_subcnt)) {
                    // Send error.
                    aborted = true;
                    break;
                }
                else if (_stalled) {
                    // Plugin entered stalled state during send(), the packet buffer has been reused, don't try to access it.
                    break;
                }
                else {
                    // Packets successfully sent.
                    addPluginPackets(out_subcnt);
                    output_packets += out_subcnt;
                }
                pkt += out_subcnt;
                data += out_subcnt;
                pkt_remain -= out_subcnt;
                out_cnt -= out_subcnt;
            }
        }

        if (_stalled) {
            // The stalled state is automatically cleared on return from send().
            // Do not manipulate the packet buffer, it may have shifted during the stalled state.
            // All our packets have already been passed to the next plugin by enterStalledState().
            pkt_cnt = 0;
            exitStalledState();
        }

        // Pass free buffers to input processor.
        // Do not transmit bitrate or input end to next (since next is input processor).
        aborted = !passPackets(pkt_cnt, 0, BitRateConfidence::LOW, false, aborted);

    } while (!aborted);

    // Close the output processor.
    debug(u"stopping the output plugin");
    _output->stop();

    debug(u"output thread %s after %'d packets (%'d output)", aborted ? u"aborted" : u"terminated", totalPacketsInThread(), output_packets);
}
