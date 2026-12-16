// The port's sound: FMOD events of the game played from data/audio (tools/build_audio.py makes it), mixed into the
// platform's 48 kHz stereo stream.
#pragma once

#include <string>

namespace mq::audio {

void init();
// A one-shot event (or a looping one, like an ambience, until stop_event).
void play_event(const std::string &event);
void stop_event(const std::string &event);
// The music: one event at a time; starting one fades out the one playing.
void play_music(const std::string &event);
void stop_music(float fade_seconds = 1.0f);
void set_volumes(float music, float sfx);
// Mixes `frames` frames into `out` (interleaved stereo): the platform's callback, and the PC build's recorder.
void mix(float *out, int frames);

} // namespace mq::audio
