//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Input or output port of a dispatch point.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tstspStage.h"
#include "tsDispatchArgs.h"

namespace ts::tsp {

    class DispatchPoint;

    //!
    //! Input or output port of a dispatch point.
    //! @ingroup libtsduck plugin
    //!
    //! A dispatch port is a stage in a branch, without thread. It takes the place of a
    //! plugin at one end of a branch. The dispatch point thread accesses the slice of the
    //! port in the branch buffer.
    //!
    class DispatchPort: public Stage
    {
        TS_NOBUILD_NOCOPY(DispatchPort);
    public:
        //!
        //! State of a port, as seen by the dispatch point.
        //!
        enum class State {
            ACTIVE,     //!< The port is active, packets are flowing.
            COMPLETED,  //!< Input port: end of input received. Output port: end of input sent.
            DEAD,       //!< Input port: abort sent upstream. Output port: downstream aborted or deadly drop.
        };

        //!
        //! Snapshot of the slice of the port in the branch buffer.
        //!
        class Slice
        {
        public:
            size_t            first = 0;          //!< Index of first packet in the buffer.
            size_t            count = 0;          //!< Total number of packets in the slice.
            size_t            contiguous = 0;     //!< Number of contiguous packets, up to the end of the buffer.
            bool              input_end = false;  //!< End of input from previous stage.
            bool              next_aborting = false;  //!< The next stage is aborting.
            BitRate           bitrate = 0;        //!< Bitrate from previous stage.
            BitRateConfidence br_confidence = BitRateConfidence::LOW;  //!< Bitrate confidence.
        };

        //!
        //! Constructor.
        //! @param [in] dispatch The dispatch point which owns the port.
        //! @param [in] index Index of the port in the inputs or outputs of the dispatch point.
        //!
        DispatchPort(DispatchPoint* dispatch, size_t index);

        //!
        //! Destructor.
        //!
        virtual ~DispatchPort() override;

        //!
        //! Get the dispatch point which owns the port.
        //! @return The dispatch point which owns the port.
        //!
        DispatchPoint* dispatch() const { return _dispatch; }

        //!
        //! Get the index of the port in the inputs or outputs of the dispatch point.
        //! @return The index of the port.
        //!
        size_t portIndex() const { return _index; }

        //!
        //! Get a snapshot of the slice of the port, under the protection of the branch mutex.
        //! @return A snapshot of the slice.
        //!
        Slice getSlice();

        //!
        //! Get the address of a packet in the branch buffer.
        //! @param [in] index Index of the packet in the buffer.
        //! @return Address of the packet.
        //!
        TSPacket* packet(size_t index) const { return _buffer->base() + index; }

        //!
        //! Get the address of a packet metadata in the branch buffer.
        //! @param [in] index Index of the packet in the buffer.
        //! @return Address of the packet metadata.
        //!
        TSPacketMetadata* metadata(size_t index) const { return _metadata->base() + index; }

        //!
        //! Set the port in aborting state and notify the previous stage.
        //!
        void abortPort();

        State state = State::ACTIVE;   //!< State of the port, only accessed by the dispatch point thread.
        PacketCounter packets = 0;     //!< Number of packets which went through the port.
        PacketCounter dropped = 0;     //!< Number of dropped packets on that port.

        // Implementation of Stage.
        virtual bool stageAborting() const override;
        virtual void setStageAborting() override;
        virtual void notifyWork() override;

    private:
        DispatchPoint*   _dispatch;
        const size_t     _index;
        std::atomic_bool _aborting = false;
    };

    //!
    //! Input port of a dispatch point (-E): tail of an upstream branch.
    //! @ingroup libtsduck plugin
    //!
    class DispatchInputPort: public DispatchPort
    {
        TS_NOBUILD_NOCOPY(DispatchInputPort);
    public:
        //!
        //! Constructor.
        //! @param [in] dispatch The dispatch point which owns the port.
        //! @param [in] index Index of the port in the inputs of the dispatch point.
        //! @param [in] args Local options of the input.
        //!
        DispatchInputPort(DispatchPoint* dispatch, size_t index, const DispatchInputLocalArgs& args);

        //!
        //! Local options of the input.
        //!
        const DispatchInputLocalArgs args;

        // Implementation of Stage.
        virtual bool isHead() const override;
        virtual bool isTail() const override;
        virtual UString stageName() const override;
    };

    //!
    //! Output port of a dispatch point (-B): head of a downstream branch.
    //! @ingroup libtsduck plugin
    //!
    class DispatchOutputPort: public DispatchPort
    {
        TS_NOBUILD_NOCOPY(DispatchOutputPort);
    public:
        //!
        //! Constructor.
        //! @param [in] dispatch The dispatch point which owns the port.
        //! @param [in] index Index of the port in the outputs of the dispatch point.
        //! @param [in] args Local options of the output.
        //!
        DispatchOutputPort(DispatchPoint* dispatch, size_t index, const DispatchOutputLocalArgs& args);

        //!
        //! Local options of the output.
        //!
        const DispatchOutputLocalArgs args;

        // Implementation of Stage.
        virtual bool isHead() const override;
        virtual bool isTail() const override;
        virtual UString stageName() const override;
    };
}
