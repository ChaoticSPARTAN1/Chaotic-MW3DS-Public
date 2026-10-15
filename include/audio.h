#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>

struct AudioSource
{
	std::string file; // basename in the same snd/ or music/ folder; empty means absent
	std::uint32_t crc = 0, bytes = 0;
	bool operator==(const AudioSource& other) const { return file == other.file && crc == other.crc && bytes == other.bytes; }
};

// Changing a source selection stops streams and frees decoded audio from the old selection.
void audioSelectFiles(const std::unordered_map<std::string, AudioSource>& files);
std::string audioSelectedFile(const std::string& file, bool music = false);
bool audioFileReady(const std::string& file, bool music = false); // selected header, extent and payload CRC

// SND1 PCM16 / SND2 IMA ADPCM use their file's sample rate under snd/ and music/.
bool audioInit(const char* dataDir);
void audioExit();
void audioCacheClear();                        // decoded sounds freed (a session ending)
unsigned long audioCacheBytes();              // decoded sound buffers held in linear memory
bool audioEnabled();

int audioStartedCount(const std::string& file);   // sounds of this file started so far
int audioDeniedCount();                           // sounds that found no free channel
// Returns an opaque generation-tagged handle, or -1 if nothing plays. Older
// non-speech one-shots can be replaced at capacity; speech and loops are kept.
int audioPlay(const std::string& file, float volume, float pan, bool loop = false, float pitch = 1.0f, bool speech = false);
int audioChannelSlot(int handle);                  // diagnostics: physical NDSP slot, -1 for an expired handle
bool audioPlaying(int channel);
void audioStop(int channel);
void audioSetMix(int channel, float volume, float pan);
float audioDuration(const std::string& file);      // seconds, read from the header
float audioLoudness(int channel);                  // RMS 0..1 around the current play position

// Loops the playlist, streaming from disk. Call audioUpdate() every frame.
void audioMusicPlay(const std::vector<std::string>& files, float volume);
// Options: overall effects (sounds and voices) and music volume, 0..1
void audioSetScales(float effects, float music);
void audioUpdate();
// Mixed DSP output for the opt-in LAN viewer, mono PCM16 at 16,364 Hz.
// Returns the newest samples since the previous read (bounded by capacity).
unsigned audioCaptureMono(short* out, unsigned capacity);
