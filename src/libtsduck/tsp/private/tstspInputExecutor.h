//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Execution context of an input plugin
//!
//----------------------------------------------------------------------------

#pragma once
#include "tstspPluginExecutor.h"
#include "tsInputPlugin.h"
#include "tsPCRAnalyzer.h"
#include "tsWatchDog.h"

namespace ts::tsp {
    //!
    //! Execution context of a tsp input plugin.
    //! This class is internal to the TSDuck library and cannot be called by applications.
    //! @ingroup libtsduck plugin
    //!
    class InputExecutor: public PluginExecutor, private WatchDogHandlerInterface
    {
        TS_NOBUILD_NOCOPY(InputExecutor);
    public:
        //!
        //! Constructor.
        //! @param [in] core Shared pointer to the transport stream processor internal core API.
        //! @param [in] tsp_options Command line options for tsp.
        //! @param [in] handlers Registry of event handlers.
        //! @param [in] plugin_options Command line options for this plugin.
        //! @param [in] attributes Creation attributes for the thread executing this plugin.
        //!
        InputExecutor(const std::shared_ptr<tsp::Core>& core,
                      const TSProcessorArgs& tsp_options,
                      const PluginEventHandlerRegistry& handlers,
                      const PluginOptions& plugin_options,
                      const ThreadAttributes& attributes);

        //!
        //! Virtual destructor.
        //!
        virtual ~InputExecutor() override;

        //!
        //! Preload the packet buffer of the branch with initial data and evaluate the initial bitrate.
        //!
        //! The buffer of the branch must have been initialized with Branch::initEmpty() first.
        //! The packets are loaded at the beginning of the buffer. The caller shall then call
        //! Branch::initPreloaded() to propagate the buffer state to all stages in the branch.
        //!
        //! Must be executed in synchronous environment, before starting all executor threads.
        //!
        //! @param [out] pkt_read Number of preloaded packets.
        //! @param [out] bitrate Initial bitrate.
        //! @param [out] br_confidence Confidence level in @a bitrate.
        //! @return True on success, false on error.
        //!
        bool preload(size_t& pkt_read, BitRate& bitrate, BitRateConfidence& br_confidence);

    private:
        InputPlugin*   _input = nullptr;           // Plugin API
        bool           _in_sync_lost = false;      // Input synchronization lost (no 0x47 at start of packet)
        bool           _plugin_completed = false;  // Input plugin reported termination.
        size_t         _instuff_start_remain = 0;
        size_t         _instuff_stop_remain = 0;
        size_t         _instuff_nullpkt_remain = 0;
        size_t         _instuff_inpkt_remain = 0;
        PCRAnalyzer    _pcr_analyzer {};           // Compute input bitrate from PCR's.
        PCRAnalyzer    _dts_analyzer {};           // Compute input bitrate from video DTS's.
        bool           _use_dts_analyzer = false;  // Use DTS analyzer, not PCR analyzer.
        WatchDog       _watchdog {};               // Watchdog when plugin does not support receive timeout.
        bool           _use_watchdog = false;      // The watchdog shall be used.
        monotonic_time _start_time {monotonic_time::clock::now()}; // Creation time, initialized with current system time.

        // Minimum number of PID's and PCR/DTS to analyze before getting a valid bitrate.
        static constexpr size_t MIN_ANALYZE_PID = 1;
        static constexpr size_t MIN_ANALYZE_PCR = 32;
        static constexpr size_t MIN_ANALYZE_DTS = 32;

        // Inherited from Thread
        virtual void main() override;

        // Implementation of WatchDogHandlerInterface
        virtual void handleWatchDogTimeout(WatchDog& watchdog) override;

        // Receive null packets.
        size_t receiveNullPackets(size_t index, size_t max_packets);

        // Encapsulation of the plugin's receive() method, checking the validity of the input.
        size_t receiveAndValidate(size_t index, size_t max_packets);

        // Encapsulation of receiveAndValidate() method, adding tsp input stuffing options.
        size_t receiveAndStuff(size_t index, size_t max_packets);

        // Encapsulation of the plugin's getBitrate() method, taking into account the tsp input
        // stuffing options. Use PCR analysis if bitrate not otherwise available.
        void getBitrate(BitRate& bitrate, BitRateConfidence& confidence);

        // Encapsulation of passPackets().
        void passInputPackets(size_t pkt_count, bool input_end);
    };
}
