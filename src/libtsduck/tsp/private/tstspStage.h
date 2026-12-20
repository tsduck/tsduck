//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Stage in a branch of a graph of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tsRingNode.h"
#include "tsTSPacket.h"
#include "tsTSPacketMetadata.h"

namespace ts::tsp {

    class Branch;

    //!
    //! Stage in a branch of a graph of plugins.
    //! @ingroup libtsduck plugin
    //!
    //! A branch is a ring of stages which share one circular packet buffer.
    //! The first stage of the ring is the "head" of the branch: an input plugin or
    //! the output of a dispatch point. The last stage of the ring is the "tail" of
    //! the branch: an output plugin or the input of a dispatch point.
    //!
    //! Each stage owns a contiguous slice (which may wrap up at the end of the buffer)
    //! of the circular buffer. The slices follow the order of the ring. The slice of
    //! the head is the free space of the buffer. When a stage has processed packets, it
    //! passes them to the next stage in the ring, using passPackets(). All slice fields
    //! of all stages in a branch are protected by the mutex of the branch.
    //!
    class Stage: public RingNode
    {
        TS_NOCOPY(Stage);
    public:
        //!
        //! Default constructor.
        //!
        Stage() = default;

        //!
        //! Destructor.
        //!
        virtual ~Stage() override;

        //!
        //! Get the branch which contains this stage.
        //! @return The address of the branch which contains this stage.
        //!
        Branch* branch() const { return _branch; }

        //!
        //! Set the branch which contains this stage.
        //! @param [in] branch The address of the branch which contains this stage.
        //!
        void setBranch(Branch* branch) { _branch = branch; }

        //!
        //! Set the initial state of the slice of buffer for this stage.
        //! Must be executed in synchronous environment, before starting all threads.
        //! @param [in] buffer Address of the packet buffer.
        //! @param [in] metadata Address of the packet metadata buffer.
        //! @param [in] pkt_first Starting index of packets area for this stage.
        //! @param [in] pkt_cnt Size of packets area for this stage.
        //! @param [in] input_end If true, there is no more packet after current ones.
        //! @param [in] aborted If true, there was a packet processor error, aborted.
        //! @param [in] bitrate Input bitrate (set by previous stage).
        //! @param [in] br_confidence Confidence level in @a bitrate.
        //!
        virtual void initBuffer(PacketBuffer*         buffer,
                                PacketMetadataBuffer* metadata,
                                size_t                pkt_first,
                                size_t                pkt_cnt,
                                bool                  input_end,
                                bool                  aborted,
                                const BitRate&        bitrate,
                                BitRateConfidence     br_confidence);

        //!
        //! Check if this stage is the head of its branch (input plugin or dispatch output).
        //! @return True if this stage is the head of its branch.
        //!
        virtual bool isHead() const = 0;

        //!
        //! Check if this stage is the tail of its branch (output plugin or dispatch input).
        //! @return True if this stage is the tail of its branch.
        //!
        virtual bool isTail() const = 0;

        //!
        //! Check if this stage is in a stalled state, its packets shall be dropped.
        //! @return True if this stage is stalled.
        //!
        virtual bool stageStalled() const { return false; }

        //!
        //! Check if this stage is aborting.
        //! @return True if this stage is aborting.
        //!
        virtual bool stageAborting() const = 0;

        //!
        //! Set this stage in aborting state.
        //!
        virtual void setStageAborting() = 0;

        //!
        //! Notify the execution context of this stage that something changed.
        //! Called under the protection of the mutex of the branch.
        //!
        virtual void notifyWork() = 0;

        //!
        //! Get a name for this stage, for debug messages.
        //! @return The name of the stage.
        //!
        virtual UString stageName() const = 0;

        //!
        //! Pass processed packets to the next stage.
        //!
        //! If this stage is the tail of the branch, the semantic of the operation is
        //! "these buffers are no longer used and can be reused by the head".
        //!
        //! @param [in] count Number of packets to pass to next stage.
        //! @param [in] bitrate Bitrate, to be passed to next stage.
        //! @param [in] br_confidence Confidence level in @a bitrate.
        //! @param [in] input_end If true, this stage will no longer produce packets.
        //! @param [in] aborted if true, this stage has encountered an error and will cease to accept packets.
        //! @return True when the stage shall continue, false when it shall stop.
        //!
        bool passPackets(size_t count, const BitRate& bitrate, BitRateConfidence br_confidence, bool input_end, bool aborted);

    protected:
        Branch*               _branch = nullptr;    //!< Branch containing this stage.
        PacketBuffer*         _buffer = nullptr;    //!< Description of shared packet buffer.
        PacketMetadataBuffer* _metadata = nullptr;  //!< Description of shared packet metadata buffer.

        // The following fields must be accessed exclusively under the protection of the branch mutex.
        size_t            _pkt_first = 0;      //!< Starting index of packets area.
        size_t            _pkt_cnt = 0;        //!< Size of packets area.
        bool              _input_end = false;  //!< No more packet after current ones.
        BitRate           _bitrate = 0;        //!< Input bitrate (set by previous stage).
        BitRateConfidence _br_confidence = BitRateConfidence::LOW;  //!< Input bitrate confidence (set by previous stage).

        //!
        //! Mark a range of packets as dropped in the circular buffer. The range may wrap up at the end of the buffer.
        //! Must be called under the protection of the branch mutex.
        //! @param [in] first Index of the first packet in the buffer.
        //! @param [in] count Number of packets to mark.
        //!
        void markDropped(size_t first, size_t count);

        //!
        //! Get the mutex of the branch.
        //! @return A reference to the mutex of the branch.
        //!
        std::recursive_mutex& branchMutex() const;
    };
}
