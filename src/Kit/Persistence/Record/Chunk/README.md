# Kit::Persistence::Record::Chunk
@brief namespace description for Kit::Persistence::Record::Chunk
@namespace Kit::Persistence::Record::Chunk @brief

The 'Chunk' namespace is responsible for reading, writing, and framing the
Record data in persistent storage.

## Read errors

A chunk read can fail for three reasons:

1. The chunk is corrupted in the persistent storage (e.g. power was lost while
   it was being written).  Re-reading does not change the outcome.
2. The media is not available.  Re-reading does not change the outcome.
3. The data was corrupted while being transferred (e.g. noise on the bus).
   Re-reading can recover the data.

Case 3 is handled by two layers:

- **Transfer errors** that the driver can detect (bus error, timeout, NAK) are
  owned by the `IMedia` instance, which performs bounded, immediate retries
  before reporting the failure.  The chunk does not retry a failed
  `IMedia::read()`.
- **Silent corruption** (the transfer succeeded, but a bit was flipped) can
  only be detected by the chunk's EDC.  When the EDC check fails, the chunk is
  re-read immediately, up to `OPTION_KIT_PERSISTENCE_RECORD_CHUNK_EDC_RETRIES`
  times (default 1).  This costs one additional read for a chunk that is
  corrupted in the storage (case 1).  A chunk whose stored data length is out of
  range (e.g. erased media) is not re-read.
