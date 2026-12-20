//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspStage.h"
#include "tstspBranch.h"


//----------------------------------------------------------------------------
// Destructor.
//----------------------------------------------------------------------------

ts::tsp::Stage::~Stage()
{
}


//----------------------------------------------------------------------------
// Get the mutex of the branch.
//----------------------------------------------------------------------------

std::recursive_mutex& ts::tsp::Stage::branchMutex() const
{
    assert(_branch != nullptr);
    return _branch->mutex();
}


//----------------------------------------------------------------------------
// Set the initial state of the buffer.
//----------------------------------------------------------------------------

void ts::tsp::Stage::initBuffer(PacketBuffer*         buffer,
                                PacketMetadataBuffer* metadata,
                                size_t                pkt_first,
                                size_t                pkt_cnt,
                                bool                  input_end,
                                bool                  aborted,
                                const BitRate&        bitrate,
                                BitRateConfidence     br_confidence)
{
    _buffer = buffer;
    _metadata = metadata;
    _pkt_first = pkt_first;
    _pkt_cnt = pkt_cnt;
    _input_end = input_end;
    _bitrate = bitrate;
    _br_confidence = br_confidence;
    if (aborted) {
        setStageAborting();
    }
}


//----------------------------------------------------------------------------
// Pass processed packets to the next stage.
//----------------------------------------------------------------------------

bool ts::tsp::Stage::passPackets(size_t count, const BitRate& bitrate, BitRateConfidence br_confidence, bool input_end, bool aborted)
{
    // We access data under the protection of the branch mutex.
    std::lock_guard<std::recursive_mutex> lock(branchMutex());

    // Update our buffer: we remove the first 'count' packets from the beginning of our slice of the buffer.
    assert(count <= _pkt_cnt);
    _pkt_first = (_pkt_first + count) % _buffer->count();
    _pkt_cnt -= count;

    // Pass the packet to the next stage. It the next stage is in a stalled state, then drop the passed
    // packets and loop to the next stage, until a non-stalled stage is found. Note that the head of the
    // branch can never be stalled. Therefore, we will stop the loop after the tail stage, at worst.
    Stage* previous = this;
    Stage* next = this;
    bool is_stalled = false;
    bool marked_dropped = false;
    do {
        next = next->ringNext<Stage>();
        is_stalled = next->stageStalled();

        // Update next stage's buffer.
        if (is_stalled) {
            // Next stage is stalled: its buffer must be empty.
            assert(next->_pkt_cnt == 0);
            assert(!next->isHead());
            // Mark all passed packets as dropped. Do it only once if we loop over several stalled stages.
            if (!marked_dropped) {
                markDropped(next->_pkt_first, count);
                marked_dropped = true;
            }
            // Move the buffer of the stalled stage after the dropped packets. This slice of buffer remains empty.
            next->_pkt_first = (next->_pkt_first + count) % _buffer->count();
        }
        else {
            // Normal case: add 'count' packets at the end of the slice of the buffer for the next stage.
            next->_pkt_cnt += count;
        }

        // Propagate bitrate and end of input flag to next stage.
        // Never propagate them to the head of the branch (from the tail).
        if (!next->isHead()) {
            next->_bitrate = bitrate;
            next->_br_confidence = br_confidence;
            next->_input_end = next->_input_end || input_end;
        }

        // Force to abort a stage when the next one is aborting. Already done in waitWork() but force immediately.
        // Don't do that if next stage is the head because there is no propagation of packets from tail to head.
        if (!next->isHead()) {
            aborted = aborted || next->stageAborting();
            if (aborted) {
                previous->setStageAborting();
                previous->notifyWork();
            }
        }

        // Wake the next stage when there is some new input data or end of input.
        if (aborted || count > 0 || input_end) {
            next->notifyWork();
        }

        previous = next;
    } while (is_stalled);

    // Wake the previous stage when we abort (propagate abort conditions backward).
    if (aborted) {
        setStageAborting();
        ringPrevious<Stage>()->notifyWork();
    }

    // Return false when the current stage shall stop.
    return !input_end && !aborted;
}


//----------------------------------------------------------------------------
// Mark a range of packets as dropped in the circular buffer.
//----------------------------------------------------------------------------

void ts::tsp::Stage::markDropped(size_t first, size_t count)
{
    assert(count <= _buffer->count());
    TSPacket* const base = _buffer->base();
    const size_t size = _buffer->count();
    for (size_t i = 0; i < count; ++i) {
        base[(first + i) % size].b[0] = 0;
    }
}
