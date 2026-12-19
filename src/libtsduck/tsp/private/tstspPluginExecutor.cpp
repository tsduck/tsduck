//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspPluginExecutor.h"
#include "tstspCore.h"
#include "tsPlugin.h"


//----------------------------------------------------------------------------
// Constructors and destructors.
//----------------------------------------------------------------------------

ts::tsp::PluginExecutor::PluginExecutor(const std::shared_ptr<tsp::Core>& core,
                                        const TSProcessorArgs& tsp_options,
                                        const PluginEventHandlerRegistry& handlers,
                                        PluginType type,
                                        const PluginOptions& plugin_options,
                                        const ThreadAttributes& attributes) :

    PluginThread(core, type, plugin_options, attributes),
    _tsp_options(tsp_options),
    _handlers(handlers)
{
    // Preset common default options.
    if (plugin() != nullptr) {
        plugin()->resetContext(tsp_options.duck_args);
    }
}

ts::tsp::PluginExecutor::~PluginExecutor()
{
    waitForTermination();
}


//----------------------------------------------------------------------------
// Number of plugins in the chain. Inherited from TSP.
//----------------------------------------------------------------------------

size_t ts::tsp::PluginExecutor::pluginCount() const
{
    // Input plugin, all processor plugins, output plugin.
    return _tsp_options.plugins.size() + 2;
}


//----------------------------------------------------------------------------
// Signal a plugin event.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::signalPluginEvent(uint32_t event_code, Object* plugin_data) const
{
    const PluginEventContext ctx(event_code, pluginName(), pluginIndex(), pluginCount(), plugin(), plugin_data, bitrate(), pluginPackets(), totalPacketsInThread());
    _handlers.callEventHandlers(ctx);
}


//----------------------------------------------------------------------------
// This method sets the current processor in an abort state.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::setAbort()
{
    // Mark the plugin as aborted and notify previous plugin to propagate abort backward.
    {
        std::lock_guard<std::recursive_mutex> lock(_core->globalMutex());
        _tsp_aborting = true;
        ringPrevious<PluginExecutor>()->_to_do.notify_one();
    }

    // Abort current operation if blocked on something.
    const auto pl = plugin();
    if (pl != nullptr) {
        pl->abort();
    }
}


//----------------------------------------------------------------------------
// Check if the plugin a real time one.
//----------------------------------------------------------------------------

bool ts::tsp::PluginExecutor::isRealTime() const
{
    return plugin() != nullptr && plugin()->isRealTime();
}


//----------------------------------------------------------------------------
// Set the initial state of the buffer.
// Executed in synchronous environment, before starting all executor threads.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::initBuffer(PacketBuffer*         buffer,
                                         PacketMetadataBuffer* metadata,
                                         size_t                pkt_first,
                                         size_t                pkt_cnt,
                                         bool                  input_end,
                                         bool                  aborted,
                                         const BitRate&        bitrate,
                                         BitRateConfidence     br_confidence)
{
    log(10, u"initBuffer(..., pkt_first = %'d, pkt_cnt = %'d, input_end = %s, aborted = %s, bitrate = %'d)", pkt_first, pkt_cnt, input_end, aborted, bitrate);

    _buffer = buffer;
    _metadata = metadata;
    _pkt_first = pkt_first;
    _pkt_cnt = pkt_cnt;
    _input_end = input_end;
    _tsp_aborting = aborted;
    _bitrate = bitrate;
    _br_confidence = br_confidence;
    _tsp_bitrate = bitrate;
    _tsp_bitrate_confidence = br_confidence;
}


//----------------------------------------------------------------------------
// Signal that the specified number of packets have been processed.
//----------------------------------------------------------------------------

bool ts::tsp::PluginExecutor::passPackets(size_t count, const BitRate& bitrate, BitRateConfidence br_confidence, bool input_end, bool aborted)
{
    log(10, u"passPackets(count = %'d, bitrate = %'d, input_end = %s, aborted = %s)", count, bitrate, input_end, aborted);

    // We access data under the protection of the global mutex.
    std::lock_guard<std::recursive_mutex> lock(_core->globalMutex());

    // Update our buffer: we remove the first 'count' packets from the beginning of our slice of the buffer.
    assert(count <= _pkt_cnt);
    _pkt_first = (_pkt_first + count) % _buffer->count();
    _pkt_cnt -= count;

    // Pass the packet to the next plugin. It the next plugin is in a stalled state, then drop the passed
    // packets and loop to the next plugin, until a non-stalled plugin is found. Note that the input plugin
    // can never be stalled. Therefore, we will stop the loop after the output plugin, at worst.
    PluginExecutor* previous = this;
    PluginExecutor* next = this;
    bool is_stalled = false;
    bool marked_dropped = false;
    do {
        next = next->ringNext<PluginExecutor>();
        is_stalled = next->isStalled();

        // Update next processor's buffer.
        if (is_stalled) {
            // Next plugin is stalled: its buffer must be empty.
            assert(next->_pkt_cnt == 0);
            assert(next->plugin()->type() != PluginType::INPUT);
            // Mark all passed packets as dropped. Do it only once if we loop over several stalled plugins.
            // The passed packets may wrap up at the end of the circular buffer.
            if (!marked_dropped) {
                markDropped(next->_pkt_first, count);
                marked_dropped = true;
            }
            // Move the buffer of the stalled plugin after the dropped packets. This slice of buffer remains empty.
            next->_pkt_first = (next->_pkt_first + count) % _buffer->count();
        }
        else {
            // Normal case: add 'count' packets at the end of the slice of the buffer for the next plugin.
            next->_pkt_cnt += count;
        }

        // Propagate bitrate and end of input flag to next plugin.
        // Never propagate them to the input plugin (when looping over a stalled output plugin),
        // like the output plugin does in the normal case.
        if (next->plugin()->type() != PluginType::INPUT) {
            next->_bitrate = bitrate;
            next->_br_confidence = br_confidence;
            next->_input_end = next->_input_end || input_end;
        }

        // Force to abort a plugin executor when the next one is aborting. Already done in waitWork() but force immediately.
        // Don't do that if next plugin is input because there is no propagation of packets from output back to input.
        if (next->plugin()->type() != PluginType::INPUT) {
            aborted = aborted || next->_tsp_aborting;
            if (aborted) {
                previous->_tsp_aborting = true; // std::atomic_bool in TSP superclass
                previous->_to_do.notify_one();
            }
        }

        // Wake the next plugin executor when there is some new input data or end of input.
        if (aborted || count > 0 || input_end) {
            next->_to_do.notify_one();
        }

        previous = next;
    } while (is_stalled);

    // Wake the previous processor when we abort (propagate abort conditions backward).
    if (aborted) {
        _tsp_aborting = true; // std::atomic_bool in TSP superclass
        ringPrevious<PluginExecutor>()->_to_do.notify_one();
    }

    // Return false when the current processor shall stop.
    return !input_end && !aborted;
}


//----------------------------------------------------------------------------
// Wait for packets to process or some error condition.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::waitWork(size_t min_pkt_cnt, size_t& pkt_first, size_t& pkt_cnt,
                                       BitRate& bitrate, BitRateConfidence& br_confidence,
                                       bool& input_end, bool& aborted, bool &timeout)
{
    log(10, u"waitWork(min_pkt_cnt = %'d, ...), input end: %s, aborting: %s", min_pkt_cnt, _input_end, _tsp_aborting);

    // Cannot allocate more than the buffer size.
    if (min_pkt_cnt > _buffer->count()) {
        debug(u"requests too many packets at a time: %'d, larger than buffer size: %'d", min_pkt_cnt, _buffer->count());
        min_pkt_cnt = _buffer->count();
    }

    // We access data under the protection of the global mutex.
    std::unique_lock<std::recursive_mutex> lock(_core->globalMutex());

    PluginExecutor* next = ringNext<PluginExecutor>();
    timeout = false;

    // Loop until enough packets are available (or some error condition).
    while (_pkt_cnt < min_pkt_cnt && !_input_end && !timeout && !next->_tsp_aborting && !_restart) {
        // If packet area for this processor is empty, wait for some packet.
        // The mutex is implicitely released, we wait for the condition
        // '_to_do' and, once we get it, implicitely relock the mutex.
        // We loop on this until packets are actually available.
        // If there is a timeout in the packet reception, call the plugin handler.
        if (_tsp_timeout.count() < 0) {
            // No timeout.
            _to_do.wait(lock);
        }
        else {
            timeout = _to_do.wait_for(lock, _tsp_timeout) == std::cv_status::timeout && !plugin()->handlePacketTimeout();
        }
    }

    // The number of returned packets is limited up to the wrap-up point of the circular buffer,
    // if allowed by the requested minimum number of packets.
    if (timeout) {
        // Nothing returned.
        pkt_cnt = 0;
    }
    else if (_pkt_first + min_pkt_cnt <= _buffer->count()) {
        // Return up to the wrap-up point. This will satisfy the requested minimum.
        pkt_cnt = std::min(_pkt_cnt, _buffer->count() - _pkt_first);
    }
    else {
        // The requested minimum does not fit into a contiguous area.
        pkt_cnt = _pkt_cnt;
    }

    pkt_first = _pkt_first;
    bitrate = _bitrate;
    br_confidence = _br_confidence;
    input_end = _input_end && pkt_cnt == _pkt_cnt;

    // Force to abort our processor when the next one is aborting.
    // Don't do that if current is output and next is input because
    // there is no propagation of packets from output back to input.
    aborted = plugin()->type() != PluginType::OUTPUT && next->_tsp_aborting;

    log(10, u"waitWork(min_pkt_cnt = %'d, pkt_first = %'d, pkt_cnt = %'d, bitrate = %'d, input_end = %s, aborted = %s, timeout = %s)",
        min_pkt_cnt, pkt_first, pkt_cnt, bitrate, input_end, aborted, timeout);
}


//----------------------------------------------------------------------------
// Called when the plugin enters "stalled" state.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::enterStalledState()
{
    // We access global data under the protection of the global mutex.
    std::lock_guard<std::recursive_mutex> lock(_core->globalMutex());

    // Declare the plugin as stalled under the protection of the global mutex. All other threads
    // check the stalled state of a plugin under the same mutex. Therefore, the stalled state
    // and the emptiness of the slice of buffer are atomically set for all other threads.
    _stalled = true;

    // Mark all packets in our slice of buffer as dropped. The slice may wrap up at the end of the buffer.
    // Warning: this may not be the right thing to do for a packet processor plugin.
    // We could hit the case where the plugin stalls after processing some but not all
    // of its slice of packets. By dropping them all, the already processed packets are
    // dropped as well. Whether this is right or not depends on the definition of the
    // stalled state and what should be done. Let's say we do it that way for now.
    const size_t count = _pkt_cnt;
    markDropped(_pkt_first, count);

    // Pass the dropped packets to the next plugin (the one which receives our packets).
    // In the circular buffer, the slice of the next plugin ends where our slice starts.
    // So, the dropped packets are appended to the slice of the next plugin and the ring
    // remains consistent. If the next plugin is stalled too, passPackets() loops over
    // all subsequent stalled plugins. Do not propagate input end or abort here: this
    // will be done by the plugin thread when it exits the stalled state.
    passPackets(count, _bitrate, _br_confidence, false, false);
}


//----------------------------------------------------------------------------
// Called by the plugin executor thread when the plugin exits "stalled" state.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::exitStalledState()
{
    if (_stalled) {
        std::lock_guard<std::recursive_mutex> lock(_core->globalMutex());
        debug(u"exiting stalled state");
        // While we were stalled, our slice of buffer remained empty.
        assert(_pkt_cnt == 0);
        _stalled = false;
    }
}


//----------------------------------------------------------------------------
// Mark a range of packets as dropped in the circular buffer.
// Must be called under the protection of the global mutex.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::markDropped(size_t first, size_t count)
{
    assert(count <= _buffer->count());
    TSPacket* const base = _buffer->base();
    const size_t size = _buffer->count();
    for (size_t i = 0; i < count; ++i) {
        base[(first + i) % size].b[0] = 0;
    }
}


//----------------------------------------------------------------------------
// Description of a restart operation (constructor).
//----------------------------------------------------------------------------

ts::tsp::PluginExecutor::RestartData::RestartData(const UStringVector& params, bool same, Report& rep) :
    report(rep),
    same_args(same),
    args(params)
{
}


//----------------------------------------------------------------------------
// Restart the plugin.
//----------------------------------------------------------------------------

void ts::tsp::PluginExecutor::restart(Report& report)
{
    restart(std::make_shared<RestartData>(UStringVector(), true, report));
}

void ts::tsp::PluginExecutor::restart(const UStringVector& params, Report& report)
{
    restart(std::make_shared<RestartData>(params, false, report));
}

void ts::tsp::PluginExecutor::restart(const RestartDataPtr& rd)
{
    // Acquire the global mutex to modify global data.
    // To avoid deadlocks, always acquire the global mutex first, then a RestartData mutex.
    {
        std::lock_guard<std::recursive_mutex> lock1(_core->globalMutex());

        // If there was a previous pending restart operation, cancel it.
        if (_restart_data != nullptr) {
            std::lock_guard<std::recursive_mutex> lock2(_restart_data->mutex);
            _restart_data->completed = true;
            _restart_data->report.error(u"restart interrupted by another concurrent restart");
            // Notify the waiting thread that its restart command is aborted.
            _restart_data->condition.notify_one();
        }

        // Declare this new restart operation.
        _restart_data = rd;
        _restart = true;

        // Signal the plugin thread that there is something to do.
        _to_do.notify_one();
    }

    // Now wait for the restart operation to complete.
    std::unique_lock<std::recursive_mutex> lock3(rd->mutex);
    rd->condition.wait(lock3, [rd]() { return rd->completed; });
}


//----------------------------------------------------------------------------
// Process a pending restart operation if there is one.
//----------------------------------------------------------------------------

bool ts::tsp::PluginExecutor::processPendingRestart(bool& restarted)
{
    // Initial check without locking: if there is no pending restart, immediate success.
    if (!_restart) {
        restarted = false;
        return true;
    }

    // Run under the protection of the global mutex.
    // To avoid deadlocks, always acquire the global mutex first, then a RestartData mutex.
    // Need improvement: the global mutex remains locked during the complete restart operation.
    // This is probably too long but some serious investigation is required before fixing this.
    std::lock_guard<std::recursive_mutex> lock1(_core->globalMutex());

    // If there is no pending restart, immediate success.
    if (!_restart || _restart_data == nullptr) {
        restarted = false;
        return true;
    }

    // There will be a restart attempt.
    restarted = true;

    // Now lock the content of the restart data.
    std::lock_guard<std::recursive_mutex> lock2(_restart_data->mutex);

    // Verbose message in the current tsp process and back to the remote tspcontrol.
    verbose(u"restarting due to remote tspcontrol");
    _restart_data->report.verbose(u"restarting plugin %s", pluginName());

    // First, stop the current execution.
    plugin()->stop();

    // Inform the TSP layer to reset plugin session accounting.
    restartPluginSession();

    // Reset the execution context to cleanup previous plugin-specific options or accumulated data.
    plugin()->resetContext(_tsp_options.duck_args);

    // Redirect error messages from command line analysis to the remote tspcontrol.
    Report* previous_report = plugin()->delegateReport(&_restart_data->report);

    bool success = false;
    if (_restart_data->same_args) {
        // Restart with same arguments, no need to reanalyze the command.
        success = plugin()->start();
    }
    else {
        // Save previous arguments to restart with the previous configuration if the restart fails with the new arguments.
        UStringVector previous_args;
        plugin()->getCommandArgs(previous_args);

        // This command line analysis shall not affect the tsp process.
        plugin()->setFlags(plugin()->getFlags() | Args::NO_HELP | Args::NO_EXIT_ON_ERROR);

        // Try to restart with the new command line arguments.
        success = plugin()->analyze(pluginName(), _restart_data->args, false) && plugin()->getOptions() && plugin()->start();

        // In case of restart failure, try to restart with the previous arguments.
        if (!success) {
            _restart_data->report.warning(u"failed to restart plugin %s, restarting with previous parameters", pluginName());
            success = plugin()->analyze(pluginName(), previous_args, false) && plugin()->getOptions() && plugin()->start();
        }
    }

    // Restore error messages to previous report.
    plugin()->delegateReport(previous_report);

    // Finally notify the calling thread that the restart is completed.
    _restart_data->completed = true;
    _restart_data->condition.notify_one();

    // Clear restart trigger.
    _restart = false;
    _restart_data.reset();

    debug(u"restarted plugin %s, status: %s", pluginName(), success);
    return success;
}
