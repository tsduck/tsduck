//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2020-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tsRISTOutputPlugin.h"
#include "tsRISTPluginData.h"
#include "tsTSDatagramOutput.h"
#include "tsPluginRepository.h"


//----------------------------------------------------------------------------
// This is a real-time plugin in all cases.
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::isRealTime()
{
    return true;
}


//----------------------------------------------------------------------------
// Stubs in the absence of librist.
//----------------------------------------------------------------------------

#if defined(TS_NO_RIST)

#define NORIST_ERROR_MSG u"This version of TSDuck was compiled without RIST support"
#define NORIST_ERROR { error(NORIST_ERROR_MSG); return false; }

class ts::RISTOutputPlugin::Guts {};
ts::RISTOutputPlugin::RISTOutputPlugin(TSP* t) : OutputPlugin(t, u"", u"") {}
ts::RISTOutputPlugin::~RISTOutputPlugin() {}
bool ts::RISTOutputPlugin::getOptions() NORIST_ERROR
bool ts::RISTOutputPlugin::start() NORIST_ERROR
bool ts::RISTOutputPlugin::stop() NORIST_ERROR
bool ts::RISTOutputPlugin::send(const TSPacket*, const TSPacketMetadata*, size_t) NORIST_ERROR
bool ts::RISTOutputPlugin::sendDatagram(const void*, size_t, bool&) NORIST_ERROR

#else


//----------------------------------------------------------------------------
// Definition of the implementation.
//----------------------------------------------------------------------------

TS_REGISTER_OUTPUT_PLUGIN(u"rist", ts::RISTOutputPlugin);

class ts::RISTOutputPlugin::Guts
{
     TS_NOBUILD_NOCOPY(Guts);
public:
     RISTOutputPlugin* parent;
     TSDatagramOutput  datagram;
     RISTPluginData    rist;
     bool              npd = false;  // null packet deletion

     // Constructor.
     Guts(RISTOutputPlugin* plugin) :
         parent(plugin),
         datagram(*plugin, TSDatagramOutputOptions::ALLOW_RS204, plugin),
         rist(*plugin)
     {
     }

     // Initialize and start the RIST context.
     bool start();
};


//----------------------------------------------------------------------------
// Output plugin constructor
//----------------------------------------------------------------------------

ts::RISTOutputPlugin::RISTOutputPlugin(TSP* tsp_) :
    OutputPlugin(tsp_, u"Send TS packets using Reliable Internet Stream Transport (RIST)", u"[options] url [url...]"),
    _guts(std::make_unique<Guts>(this))
{
    _guts->datagram.defineArgs(*this);
    _guts->rist.defineArgs(*this);

    option(u"multiple", 'm');
    help(u"multiple", u"When the receiver peer disconnects, wait for another one and continue.");

    option(u"null-packet-deletion", 'n');
    help(u"null-packet-deletion", u"Enable null packet deletion. The receiver needs to support this.");

    option<cn::milliseconds>(u"restart-delay");
    help(u"restart-delay", u"With --multiple, wait the specified delay before restarting.");
}

ts::RISTOutputPlugin::~RISTOutputPlugin()
{
}


//----------------------------------------------------------------------------
// Output get command line options
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::getOptions()
{
    _multiple = present(u"multiple");
    getChronoValue(_restart_delay, u"restart-delay");
    _guts->npd = present(u"null-packet-deletion");
    return _guts->datagram.loadArgs(duck, *this) && _guts->rist.loadArgs(duck, *this);
}


//----------------------------------------------------------------------------
// Output start method
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::start()
{
    if (_guts->rist.ctx != nullptr) {
        error(u"already started");
        return false;
    }

    // Initialize the datagram output.
    if (!_guts->datagram.open()) {
        return false;
    }

    // With --multiple, will connect when first packet is sent.
    if (_multiple || _guts->start()) {
        return true;
    }
    else {
        _guts->datagram.close(0, true);
        return false;
    }
}


//----------------------------------------------------------------------------
// Output stop method
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::stop()
{
    _guts->datagram.close(tsp->bitrate(), true);
    _guts->rist.cleanup();
    return true;
}


//----------------------------------------------------------------------------
// Initialize and start the RIST context.
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::Guts::start()
{
    // Initialize the RIST context.
    parent->debug(u"calling rist_sender_create, profile: %d", rist.profile);
    if (::rist_sender_create(&rist.ctx, rist.profile, 0, &rist.log) != 0) {
        parent->error(u"error in rist_sender_create");
        return false;
    }

    // Add null packet deletion option if requested.
    if (npd && ::rist_sender_npd_enable(rist.ctx) < 0) {
        parent->error(u"error setting null-packet deletion");
        rist.cleanup();
        return false;
    }

    // Add all peers to the RIST context.
    if (!rist.addPeers()) {
        rist.cleanup();
        return false;
    }

    // Start transmission.
    parent->debug(u"calling rist_start");
    if (::rist_start(rist.ctx) != 0) {
        parent->error(u"error starting RIST transmission");
        rist.cleanup();
        return false;
    }
    return true;
}


//----------------------------------------------------------------------------
// Send packets method.
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::send(const TSPacket* packets, const TSPacketMetadata* metadata, size_t packet_count)
{
    return _guts->datagram.send(packets, metadata, packet_count, tsp->bitrate());
}


//----------------------------------------------------------------------------
// Implementation of TSDatagramOutputHandlerInterface: send one datagram.
//----------------------------------------------------------------------------

bool ts::RISTOutputPlugin::sendDatagram(const void* address, size_t size, bool& drop_remaining_packets)
{
    // Loop on restart with multiple sessions.
    for (;;) {

        // If not connected, do it now (--multiple mode, either first packet or reconnecting after failure and wait).
        if (_guts->rist.ctx == nullptr) {
            // Declare the plugin as stalled. The connection may take a long time, especially in listener mode.
            if (!drop_remaining_packets) {
                drop_remaining_packets = tsp->startStalled();
            }
            // Try to connect. May take a long time.
            if (!_guts->start()) {
                // Failed to connect, give up.
                return false;
            }
            // If we were stalled, needs to return asap with success because packets were dropped.
            if (drop_remaining_packets) {
                return true;
            }
        }

        // Build a RIST data block describing the data to send.
        ::rist_data_block dblock;
        TS_ZERO(dblock);
        dblock.payload = address;
        dblock.payload_len = size;

        // Send the RIST message. Loop until everything is gone.
        while (dblock.payload_len > 0) {
            const int res = ::rist_sender_data_write(_guts->rist.ctx, &dblock);
            if (res <= 0) {
                error(u"error sending data to RIST");
                break;
            }
            else {
                const size_t sent = std::min<size_t>(dblock.payload_len, res);
                dblock.payload = reinterpret_cast<const uint8_t*>(dblock.payload) + sent;
                dblock.payload_len -= sent;
            }
        }

        if (dblock.payload_len == 0) {
            // Successfully sent.
            return true;
        }
        else if (!_multiple) {
            // Send error, no multiple sessions, terminate here.
            return false;
        }
        else {
            // Multiple sessions, close context and re-open after looping back to acquire another receiver.
            _guts->rist.cleanup();

            // Declare the plugin as stalled during the wait time.
            if (_restart_delay > cn::milliseconds::zero()) {
                drop_remaining_packets = tsp->startStalled();
                std::this_thread::sleep_for(_restart_delay);
            }
        }
    }
}

#endif // TS_NO_RIST
