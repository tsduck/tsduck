//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Core of the TSP Transport Stream Processor.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsPluginEventHandlerRegistry.h"
#include "tsTSProcessorArgs.h"
#include "tsTSPacket.h"
#include "tsTSPacketMetadata.h"

namespace ts {

    // Forward class declarations for private part.
    namespace tsp {
        class Graph;
        class ControlServer;
        class Core;
    }

    //!
    //! Core of the TSP Transport Stream Processor.
    //! This class is used by the @a tsp utility.
    //! It can also be used in other applications to run a graph of plugins.
    //! @ingroup libtsduck plugin
    //!
    class TSDUCKDLL TSProcessor: public PluginEventHandlerRegistry
    {
        TS_NOBUILD_NOCOPY(TSProcessor);
    public:
        //!
        //! Constructor.
        //! @param [in,out] report Where to report errors, logs, etc.
        //! This object will be used concurrently by all plugin execution threads.
        //! Consequently, it must be thread-safe. For performance reasons, it should
        //! be asynchronous (see for instance class AsyncReport).
        //!
        TSProcessor(Report& report);

        //!
        //! Destructor.
        //! It waits for termination of the TS processing if it is running.
        //!
        ~TSProcessor();

        //!
        //! Get a reference to the report object for the TS processor.
        //! @return A reference to the report object for the TS processor.
        //!
        Report& report() const { return _report; }

        //!
        //! Start the TS processing.
        //! @param [in] args Arguments and options.
        //! @return True on success, false on failure to start.
        //!
        bool start(const TSProcessorArgs& args);

        //!
        //! Check if the TS processing is started.
        //! @return True if the processing is in progress, false otherwise.
        //!
        bool isStarted();

        //!
        //! Abort the processing.
        //! The method can be invoked from any thread, including an interrupt handler for instance.
        //!
        void abort();

        //!
        //! Suspend the calling thread until TS processing is completed.
        //!
        void waitForTermination();

        //!
        //! Switch to another input of a dispatch point.
        //! @param [in] dispatch Name of the dispatch point.
        //! @param [in] index Index of the new input in the dispatch point.
        //! @return True on success, false if the dispatch point or the input index are invalid.
        //!
        bool switchInput(const UString& dispatch, size_t index);

        //!
        //! Switch to the next input of a dispatch point.
        //! @param [in] dispatch Name of the dispatch point.
        //! @return True on success, false if the dispatch point is invalid.
        //!
        bool nextInput(const UString& dispatch);

        //!
        //! Switch to the previous input of a dispatch point.
        //! @param [in] dispatch Name of the dispatch point.
        //! @return True on success, false if the dispatch point is invalid.
        //!
        bool previousInput(const UString& dispatch);

        //!
        //! Get the current input of a dispatch point.
        //! @param [in] dispatch Name of the dispatch point.
        //! @return Index of the current input, NPOS if the dispatch point is invalid.
        //!
        size_t currentInput(const UString& dispatch);

    private:
        Report&                    _report;               // Common log object.
        TSProcessorArgs            _tsp_options {};       // TS processing options.
        std::shared_ptr<tsp::Core> _core {};              // TS process core API.
        std::recursive_mutex       _mutex {};             // Protect the state of the TS processor.
        std::atomic_bool           _terminating = false;  // In the process of terminating everything.
        tsp::Graph*                _graph = nullptr;      // Graph of plugins.
        tsp::ControlServer*        _control = nullptr;    // TSP control command server thread.

        // Deallocate and cleanup internal resources.
        void cleanupInternal();
    };
}
