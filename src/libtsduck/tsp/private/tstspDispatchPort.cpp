//----------------------------------------------------------------------------
//
// TSDuck - The MPEG Transport Stream Toolkit
// Copyright (c) 2005-2026, Thierry Lelegard
// BSD-2-Clause license, see LICENSE.txt file or https://tsduck.io/license
//
//----------------------------------------------------------------------------

#include "tstspDispatchPort.h"
#include "tstspDispatchPoint.h"


//----------------------------------------------------------------------------
// Generic port.
//----------------------------------------------------------------------------

ts::tsp::DispatchPort::DispatchPort(DispatchPoint* dispatch, size_t index) :
    _dispatch(dispatch),
    _index(index)
{
}

ts::tsp::DispatchPort::~DispatchPort()
{
}

bool ts::tsp::DispatchPort::stageAborting() const
{
    return _aborting;
}

void ts::tsp::DispatchPort::setStageAborting()
{
    _aborting = true;
}

void ts::tsp::DispatchPort::notifyWork()
{
    // Called under the protection of the branch mutex.
    // The order "branch mutex, then dispatch mutex" is the only allowed one.
    _dispatch->signal();
}

ts::tsp::DispatchPort::Slice ts::tsp::DispatchPort::getSlice()
{
    Slice slice;
    std::lock_guard<std::recursive_mutex> lock(branchMutex());
    slice.first = _pkt_first;
    slice.count = _pkt_cnt;
    slice.contiguous = std::min(_pkt_cnt, _buffer->count() - _pkt_first);
    slice.input_end = _input_end;
    slice.next_aborting = ringNext<Stage>()->stageAborting();
    slice.bitrate = _bitrate;
    slice.br_confidence = _br_confidence;
    return slice;
}

void ts::tsp::DispatchPort::abortPort()
{
    std::lock_guard<std::recursive_mutex> lock(branchMutex());
    _aborting = true;
    ringPrevious<Stage>()->notifyWork();
    ringNext<Stage>()->notifyWork();
}


//----------------------------------------------------------------------------
// Input port.
//----------------------------------------------------------------------------

ts::tsp::DispatchInputPort::DispatchInputPort(DispatchPoint* dispatch, size_t index, const DispatchInputLocalArgs& local_args) :
    DispatchPort(dispatch, index),
    args(local_args)
{
}

bool ts::tsp::DispatchInputPort::isHead() const
{
    return false;
}

bool ts::tsp::DispatchInputPort::isTail() const
{
    return true;
}

ts::UString ts::tsp::DispatchInputPort::stageName() const
{
    return UString::Format(u"-E %s (input %d)", dispatch()->name(), portIndex());
}


//----------------------------------------------------------------------------
// Output port.
//----------------------------------------------------------------------------

ts::tsp::DispatchOutputPort::DispatchOutputPort(DispatchPoint* dispatch, size_t index, const DispatchOutputLocalArgs& local_args) :
    DispatchPort(dispatch, index),
    args(local_args)
{
}

bool ts::tsp::DispatchOutputPort::isHead() const
{
    return true;
}

bool ts::tsp::DispatchOutputPort::isTail() const
{
    return false;
}

ts::UString ts::tsp::DispatchOutputPort::stageName() const
{
    return UString::Format(u"-B %s (output %d)", dispatch()->name(), portIndex());
}
