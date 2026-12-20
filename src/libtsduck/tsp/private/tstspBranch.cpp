//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspBranch.h"


//----------------------------------------------------------------------------
// Constructor and destructor.
//----------------------------------------------------------------------------

ts::tsp::Branch::Branch(size_t index) :
    _index(index)
{
}

ts::tsp::Branch::~Branch()
{
    // Unlink all stages (they are not owned by the branch).
    for (auto st : _stages) {
        st->ringRemove();
    }
    _stages.clear();
    delete _packet_buffer;
    delete _metadata_buffer;
    _packet_buffer = nullptr;
    _metadata_buffer = nullptr;
}


//----------------------------------------------------------------------------
// Add a stage at the end of the branch.
//----------------------------------------------------------------------------

void ts::tsp::Branch::addStage(Stage* stage)
{
    assert(stage != nullptr);
    if (!_stages.empty()) {
        stage->ringInsertAfter(_stages.back());
    }
    stage->setBranch(this);
    _stages.push_back(stage);
}


//----------------------------------------------------------------------------
// Allocate the packet buffers of the branch.
//----------------------------------------------------------------------------

bool ts::tsp::Branch::allocateBuffers(size_t packet_count, Report& report)
{
    delete _packet_buffer;
    delete _metadata_buffer;

    _packet_buffer = new PacketBuffer(packet_count);
    if (!_packet_buffer->isLocked()) {
        report.debug(u"tsp: branch %d: buffer failed to lock into physical memory (%d: %s), risk of real-time issue",
                     _index, _packet_buffer->lockErrorCode().value(), _packet_buffer->lockErrorCode().message());
    }
    report.debug(u"tsp: branch %d: buffer size: %'d TS packets, %'d bytes", _index, _packet_buffer->count(), _packet_buffer->count() * PKT_SIZE);

    // Buffer for the packet metadata. A packet and its metadata have the same index in their respective buffer.
    _metadata_buffer = new PacketMetadataBuffer(_packet_buffer->count());
    return true;
}


//----------------------------------------------------------------------------
// Initialize the buffer.
//----------------------------------------------------------------------------

void ts::tsp::Branch::initEmpty(const BitRate& bitrate, BitRateConfidence br_confidence)
{
    initPreloaded(0, bitrate, br_confidence);
}

void ts::tsp::Branch::initPreloaded(size_t pkt_count, const BitRate& bitrate, BitRateConfidence br_confidence)
{
    assert(_stages.size() >= 2);
    const size_t size = _packet_buffer->count();
    assert(pkt_count <= size);

    // The head owns the free space, after the preloaded packets.
    _stages[0]->initBuffer(_packet_buffer, _metadata_buffer, pkt_count % size, size - pkt_count, false, false, bitrate, br_confidence);

    // The next stage gets the preloaded packets.
    _stages[1]->initBuffer(_packet_buffer, _metadata_buffer, 0, pkt_count, false, false, bitrate, br_confidence);

    // All other stages have an empty slice.
    for (size_t i = 2; i < _stages.size(); ++i) {
        _stages[i]->initBuffer(_packet_buffer, _metadata_buffer, 0, 0, false, false, bitrate, br_confidence);
    }
}
