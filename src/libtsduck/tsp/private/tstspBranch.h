//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------
//!
//!  @file
//!  Transport stream processor: Branch in a graph of plugins.
//!
//----------------------------------------------------------------------------

#pragma once
#include "tstspStage.h"
#include "tsReport.h"

namespace ts::tsp {
    //!
    //! Branch in a graph of plugins.
    //! @ingroup libtsduck plugin
    //!
    //! A branch is a linear chain of stages: a head (input plugin or output of a dispatch point),
    //! packet processor plugins and a tail (output plugin or input of a dispatch point). All stages
    //! share one circular packet buffer, protected by one mutex. The stages are not owned by the branch.
    //!
    class Branch
    {
        TS_NOBUILD_NOCOPY(Branch);
    public:
        //!
        //! Constructor.
        //! @param [in] index Index of the branch in the graph.
        //!
        explicit Branch(size_t index);

        //!
        //! Destructor.
        //!
        ~Branch();

        //!
        //! Get the index of the branch in the graph.
        //! @return The index of the branch in the graph.
        //!
        size_t index() const { return _index; }

        //!
        //! Get the mutex which protects the packet flow in the branch.
        //! @return A reference to the mutex of the branch.
        //!
        std::recursive_mutex& mutex() { return _mutex; }

        //!
        //! Add a stage at the end of the branch.
        //! The first added stage is the head, the last one is the tail.
        //! @param [in] stage The stage to add.
        //!
        void addStage(Stage* stage);

        //!
        //! Get the head stage of the branch.
        //! @return The head stage of the branch.
        //!
        Stage* head() const { return _stages.empty() ? nullptr : _stages.front(); }

        //!
        //! Get the tail stage of the branch.
        //! @return The tail stage of the branch.
        //!
        Stage* tail() const { return _stages.empty() ? nullptr : _stages.back(); }

        //!
        //! Get all stages of the branch, in ring order.
        //! @return A constant reference to the vector of stages.
        //!
        const std::vector<Stage*>& stages() const { return _stages; }

        //!
        //! Allocate the packet buffers of the branch.
        //! @param [in] packet_count Number of packets in the buffer.
        //! @param [in,out] report Where to report errors.
        //! @return True on success, false on error.
        //!
        bool allocateBuffers(size_t packet_count, Report& report);

        //!
        //! Get the packet buffer of the branch.
        //! @return The address of the packet buffer.
        //!
        PacketBuffer* buffer() const { return _packet_buffer; }

        //!
        //! Get the packet metadata buffer of the branch.
        //! @return The address of the packet metadata buffer.
        //!
        PacketMetadataBuffer* metadata() const { return _metadata_buffer; }

        //!
        //! Initialize an empty buffer: the head owns all the buffer as free space, all other stages are empty.
        //! @param [in] bitrate Initial bitrate.
        //! @param [in] br_confidence Confidence level in @a bitrate.
        //!
        void initEmpty(const BitRate& bitrate, BitRateConfidence br_confidence);

        //!
        //! Initialize the buffer with packets which were preloaded in the head stage.
        //! @param [in] pkt_count Number of packets which were loaded at the beginning of the buffer.
        //! @param [in] bitrate Initial bitrate.
        //! @param [in] br_confidence Confidence level in @a bitrate.
        //!
        void initPreloaded(size_t pkt_count, const BitRate& bitrate, BitRateConfidence br_confidence);

    private:
        const size_t          _index;
        std::recursive_mutex  _mutex {};
        std::vector<Stage*>   _stages {};
        PacketBuffer*         _packet_buffer = nullptr;
        PacketMetadataBuffer* _metadata_buffer = nullptr;
    };
}
