// Sound on the GIGA's 3.5 mm audio jack.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace audio {

void begin(uint32_t sampleRate);
// Queues samples. Call it on every pass of the main loop, also without any, so
// that what has been played is replaced by silence.
void write(const int16_t *samples, size_t count);

} // namespace audio
