//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Input selection strategies of a dispatch point.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsDispatchArgs.h"

namespace ts::tsp {
    //!
    //! Abstract base class of input selection strategies of a dispatch point.
    //! @ingroup libtsduck plugin
    //!
    //! An input selector is used by the dispatch point thread only. It is not thread-safe.
    //!
    class InputSelector
    {
        TS_NOBUILD_NOCOPY(InputSelector);
    public:
        //!
        //! Status of one input, as provided by the dispatch point.
        //!
        class Status
        {
        public:
            bool           completed = false;  //!< The input is completed (or dead), it will never produce packets again.
            size_t         count = 0;          //!< Number of packets which are currently available.
            monotonic_time last_received {};   //!< Last time packets were available on this input.
        };

        //!
        //! Create an input selector for a given input mode.
        //! @param [in] mode Input mode.
        //! @param [in] input_count Number of inputs.
        //! @param [in] first Index of the first input to use.
        //! @param [in] primary Index of the primary input, NPOS if there is none.
        //! @param [in] timeout Receive timeout. Zero means none.
        //! @return A new input selector. Must be deleted by the caller.
        //!
        static InputSelector* Create(DispatchInputMode mode, size_t input_count, size_t first, size_t primary, cn::milliseconds timeout);

        //!
        //! Virtual destructor.
        //!
        virtual ~InputSelector();

        //!
        //! Select the inputs to serve.
        //! @param [in] status Current status of all inputs.
        //! @param [in] now Current time.
        //! @param [out] serve Indexes of inputs to serve (packets are dispatched).
        //! @param [out] drain Indexes of inputs to drain (packets are dropped).
        //!
        virtual void select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain) = 0;

        //!
        //! Get the index of the current input.
        //! @return The index of the current input. Meaningless in mix mode.
        //!
        size_t current() const { return _current; }

        //!
        //! Request a switch to another input (remote control).
        //! @param [in] index Index of the new input.
        //! @return True on success, false if @a index is invalid.
        //!
        bool requestSwitch(size_t index);

        //!
        //! Get the last input switch since the last call and clear it.
        //! @param [out] previous Previous input.
        //! @param [out] next New input.
        //! @return True if a switch occurred.
        //!
        bool getSwitchEvent(size_t& previous, size_t& next);

        //!
        //! Get the maximum duration to wait before calling select() again.
        //! @param [in] status Current status of all inputs.
        //! @param [in] now Current time.
        //! @return Maximum duration to wait. Negative means infinite.
        //!
        virtual cn::milliseconds maxWait(const std::vector<Status>& status, monotonic_time now) const;

    protected:
        //!
        //! Constructor for subclasses.
        //! @param [in] input_count Number of inputs.
        //! @param [in] first Index of the first input to use.
        //! @param [in] primary Index of the primary input, NPOS if there is none.
        //! @param [in] timeout Receive timeout. Zero means none.
        //!
        InputSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout);

        const size_t           _input_count;       //!< Number of inputs.
        const size_t           _primary;           //!< Primary input or NPOS.
        const cn::milliseconds _timeout;           //!< Receive timeout.
        size_t                 _current = 0;       //!< Current input.
        size_t                 _requested = NPOS;  //!< Requested input by remote control.

        //!
        //! Common selection of the current input (sequential and live modes).
        //! @param [in] status Current status of all inputs.
        //! @param [in] now Current time.
        //!
        void selectCurrent(const std::vector<Status>& status, monotonic_time now);

        //!
        //! Switch to another input.
        //! @param [in] index Index of the new input.
        //!
        void switchTo(size_t index);

        //!
        //! Find the next non-completed input after a given one.
        //! @param [in] status Current status of all inputs.
        //! @param [in] start Start searching after this index.
        //! @return Index of the next non-completed input or NPOS if there is none (other than @a start).
        //!
        size_t nextActive(const std::vector<Status>& status, size_t start) const;

    private:
        bool   _switched = false;
        size_t _switch_previous = 0;
        size_t _switch_next = 0;
    };

    //!
    //! Sequential input selection: one input at a time, other inputs are blocked.
    //! @ingroup libtsduck plugin
    //!
    class SequentialSelector: public InputSelector
    {
        TS_NOBUILD_NOCOPY(SequentialSelector);
    public:
        //!
        //! Constructor.
        //! @param [in] input_count Number of inputs.
        //! @param [in] first Index of the first input to use.
        //! @param [in] primary Index of the primary input, NPOS if there is none.
        //! @param [in] timeout Receive timeout. Zero means none.
        //!
        SequentialSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout);

        // Inherited methods.
        virtual void select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain) override;
    };

    //!
    //! Live input selection: one input at a time, packets from other inputs are dropped.
    //! @ingroup libtsduck plugin
    //!
    class LiveSelector: public InputSelector
    {
        TS_NOBUILD_NOCOPY(LiveSelector);
    public:
        //!
        //! Constructor.
        //! @param [in] input_count Number of inputs.
        //! @param [in] first Index of the first input to use.
        //! @param [in] primary Index of the primary input, NPOS if there is none.
        //! @param [in] timeout Receive timeout. Zero means none.
        //!
        LiveSelector(size_t input_count, size_t first, size_t primary, cn::milliseconds timeout);

        // Inherited methods.
        virtual void select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain) override;
    };

    //!
    //! Mix input selection: all inputs are served as packets arrive.
    //! @ingroup libtsduck plugin
    //!
    class MixSelector: public InputSelector
    {
        TS_NOBUILD_NOCOPY(MixSelector);
    public:
        //!
        //! Constructor.
        //! @param [in] input_count Number of inputs.
        //!
        MixSelector(size_t input_count);

        // Inherited methods.
        virtual void select(const std::vector<Status>& status, monotonic_time now, std::vector<size_t>& serve, std::vector<size_t>& drain) override;
        virtual cn::milliseconds maxWait(const std::vector<Status>& status, monotonic_time now) const override;

    private:
        size_t _next_first = 0;  // Round robin start.
    };
}
