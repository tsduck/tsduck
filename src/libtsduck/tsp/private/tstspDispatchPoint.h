//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Dispatch point in a graph of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tstspDispatchPort.h"
#include "tstspInputSelector.h"
#include "tstspDispatchEventNotifier.h"
#include "tsThread.h"
#include "tsReport.h"

namespace ts::tsp {
    //!
    //! Dispatch point in a graph of plugins.
    //! @ingroup libtsduck plugin
    //!
    //! A dispatch point receives packets from one or more input branches (-E) and
    //! copies them into one or more output branches (-B). Each dispatch point has its
    //! own thread. The ports of the dispatch point are passive stages at the ends of
    //! the branches.
    //!
    //! Synchronization: the dispatch point has its own mutex which protects only its
    //! internal state. The ports call signal() under the protection of their branch
    //! mutex. The dispatch thread never holds its own mutex while locking a branch
    //! mutex and never holds two branch mutexes at the same time.
    //!
    class DispatchPoint: public Thread
    {
        TS_NOBUILD_NOCOPY(DispatchPoint);
    public:
        //!
        //! Constructor.
        //! @param [in] name Name of the dispatch point.
        //! @param [in] args Global options of the dispatch point.
        //! @param [in,out] report Where to report messages.
        //!
        DispatchPoint(const UString& name, const DispatchArgs& args, Report& report);

        //!
        //! Destructor.
        //!
        virtual ~DispatchPoint() override;

        //!
        //! Get the name of the dispatch point.
        //! @return The name of the dispatch point.
        //!
        const UString& name() const { return _name; }

        //!
        //! Get the global options of the dispatch point.
        //! @return A constant reference to the global options.
        //!
        const DispatchArgs& args() const { return _args; }

        //!
        //! Add an input port. The port is owned by the dispatch point.
        //! @param [in] args Local options of the input.
        //! @return The new input port.
        //!
        DispatchInputPort* addInput(const DispatchInputLocalArgs& args);

        //!
        //! Add an output port. The port is owned by the dispatch point.
        //! @param [in] args Local options of the output.
        //! @return The new output port.
        //!
        DispatchOutputPort* addOutput(const DispatchOutputLocalArgs& args);

        //!
        //! Get all input ports.
        //! @return A constant reference to the vector of input ports.
        //!
        const std::vector<DispatchInputPort*>& inputs() const { return _inputs; }

        //!
        //! Get all output ports.
        //! @return A constant reference to the vector of output ports.
        //!
        const std::vector<DispatchOutputPort*>& outputs() const { return _outputs; }

        //!
        //! Prepare the dispatch point after all ports were added.
        //! @param [in,out] report Where to report errors.
        //! @return True on success, false on error.
        //!
        bool prepare(Report& report);

        //!
        //! Get the index of the first input to use.
        //! @return The index of the first input to use.
        //!
        size_t firstInput() const { return _first_input; }

        //!
        //! Notify the dispatch point thread that something changed in one of its ports.
        //! Can be called under the protection of a branch mutex.
        //!
        void signal();

        //!
        //! Abort the dispatch point.
        //! Must not be called under the protection of a branch mutex.
        //!
        void abort();

        //!
        //! Switch to another input (remote control).
        //! @param [in] index Index of the new input.
        //! @return True on success, false if @a index is invalid.
        //!
        bool switchInput(size_t index);

        //!
        //! Switch to the next input (remote control).
        //!
        void nextInput();

        //!
        //! Switch to the previous input (remote control).
        //!
        void previousInput();

        //!
        //! Get the index of the current input.
        //! @return The index of the current input.
        //!
        size_t currentInput() const { return _current; }

    private:
        const UString                    _name;
        const DispatchArgs               _args;
        Report                           _log;
        std::vector<DispatchInputPort*>  _inputs {};
        std::vector<DispatchOutputPort*> _outputs {};
        std::unique_ptr<InputSelector>   _selector {};
        std::unique_ptr<DispatchEventNotifier> _notifier {};
        size_t                           _first_input = 0;
        std::atomic<size_t>              _current = 0;

        // Protected by _mutex.
        std::mutex                       _mutex {};
        std::condition_variable          _cond {};
        bool                             _pending = false;
        bool                             _terminate = false;
        size_t                           _switch_request = NPOS;

        // Working data of the dispatch thread.
        std::vector<InputSelector::Status> _status {};
        std::vector<size_t>              _serve {};
        std::vector<size_t>              _drain {};

        // Implementation of Thread.
        virtual void main() override;

        // Execute one dispatch step. Return true if some progress was made.
        bool step(bool& closed);

        // Dispatch packets from one input. Return true if some progress was made.
        bool dispatchInput(DispatchInputPort* input, BitRate bitrate, BitRateConfidence br_confidence);

        // Count active outputs.
        size_t activeOutputs() const;
    };
}
