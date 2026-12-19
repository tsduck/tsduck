//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2020-2026, Lola Delannoy
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Secure Reliable Transport (SRT) output plugin for tsp.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsOutputPlugin.h"
#include "tsTSDatagramOutput.h"
#include "tsSRTSocket.h"

namespace ts {
    //!
    //! Secure Reliable Transport (SRT) output plugin for tsp.
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL SRTOutputPlugin: public OutputPlugin, private TSDatagramOutputHandlerInterface
    {
        TS_PLUGIN_CONSTRUCTORS(SRTOutputPlugin);
    public:
        // Implementation of plugin API.
        virtual bool getOptions() override;
        virtual bool start() override;
        virtual bool stop() override;
        virtual bool isRealTime() override;
        virtual bool send(const TSPacket*, const TSPacketMetadata*, size_t) override;

    private:
        // Command line options.
        bool             _multiple = false;    // Accept multiple (sequential) connections.
        cn::milliseconds _restart_delay {};    // If _multiple, wait before reconnecting.

        // Working data.
        TSDatagramOutput _datagram {*this, TSDatagramOutputOptions::ALLOW_RS204, this}; // Buffering TS packets.
        SRTSocket        _sock {this};         // Outgoing SRT socket.

        // Connect to the peer (client mode), or wait for a peer to connect (listener mode).
        bool connectPeer();

        // Implementation of TSDatagramOutputHandlerInterface.
        virtual bool sendDatagram(const void* address, size_t size, bool& drop_remaining_packets) override;
    };
}
