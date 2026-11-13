#include "audio.h"
#include "datapath.h"

#include "linear.h"

#include <3ds.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <list>
#include <unordered_map>
#include <vector>

#include "log.h"

static bool s_enabled = false;
static std::string s_dataDir;
static std::unordered_map<std::string, AudioSource> s_files;

static const AudioSource* sourceFor(const std::string& file, bool music)
{
	auto found = s_files.find(std::string(music ? "music/" : "snd/") + file);
	return found == s_files.end() ? nullptr : &found->second;
}

std::string audioSelectedFile(const std::string& file, bool music)
{
	const AudioSource* source = sourceFor(file, music);
	return source ? source->file : file;
}

struct SoundHeader { char magic[4]; u32 rate, samples; };

// Profile CRCs are checked when audio is first used, so loading the world's
// metadata does not read gigabytes of voice payloads into the SD bus.
static bool soundHeader(FILE* file, SoundHeader& header, const AudioSource* source)
{
	if (fread(&header, sizeof(header), 1, file) != 1
		|| (memcmp(header.magic, "SND1", 4) && memcmp(header.magic, "SND2", 4))
		|| header.rate < 8000 || header.rate > 48000 || !header.samples) return false;
	const u64 payload = memcmp(header.magic, "SND2", 4) == 0
		? ((u64)header.samples + 1) / 2 : (u64)header.samples * 2;
	if (payload > 128 * 1024 * 1024 || fseek(file, 0, SEEK_END)) return false;
	const long bytes = ftell(file);
	// Older SND2 packs omitted the last encoded byte for an odd sample count.
	// Their effect loader supplied a zero byte. Keep those private packs usable;
	// newly profiled audio always has the exact complete payload.
	const bool legacyOdd = !source && !memcmp(header.magic, "SND2", 4) && (header.samples & 1)
		&& bytes >= 12 && (u64)bytes + 1 == sizeof(header) + payload;
	// Early Impact Effects conversions understated the sample count and left
	// trailing encoded bytes. Preserve their former bounded-prefix playback.
	const bool legacyExtra = !source && bytes >= 12 && (u64)bytes >= sizeof(header) + payload
		&& bytes <= 128 * 1024 * 1024;
	if (bytes < 0 || ((u64)bytes != sizeof(header) + payload && !legacyOdd && !legacyExtra)
		|| fseek(file, 0, SEEK_SET)) return false;
	if (source)
	{
		if (source->bytes != (u32)bytes) return false;
		uLong crc = crc32(0L, Z_NULL, 0);
		unsigned char buffer[8192]; size_t count;
		while ((count = fread(buffer, 1, sizeof(buffer), file))) crc = crc32(crc, buffer, count);
		if (ferror(file) || crc != source->crc) return false;
	}
	return fseek(file, sizeof(header), SEEK_SET) == 0;
}

// Verify a selected soundtrack before starting its paired movie.
bool audioFileReady(const std::string& file, bool music)
{
	const std::string selected = audioSelectedFile(file, music);
	if (selected.empty()) return false;
	const std::string path = music ? s_dataDir + "/music/" + selected : shardedPath(s_dataDir, "snd", selected);
	FILE* input = fopen(path.c_str(), "rb");
	if (!input) return false;
	SoundHeader header;
	const bool valid = soundHeader(input, header, sourceFor(file, music));
	fclose(input);
	return valid;
}

// IMA ADPCM ('SND2', encoded by Python's audioop.lin2adpcm: first sample in the high nibble)
static const int kImaIndex[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
static const int kImaStep[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
	97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
	724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
	4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
	18500, 20350, 22385, 24623, 27086, 29794, 32767 };

struct AdpcmState
{
	int pred = 0, index = 0;
	bool low = false;          // next sample comes from the low nibble of `byte`
	u8 byte = 0;
};

// Decodes n samples, pulling bytes from `in` (advanced as it goes)
static void adpcmDecode(AdpcmState& st, const u8*& in, s16* out, u32 n)
{
	for (u32 i = 0; i < n; i++)
	{
		int delta;
		if (st.low)
			delta = st.byte & 15;
		else
		{
			st.byte = *in++;
			delta = st.byte >> 4;
		}
		st.low = !st.low;
		int step = kImaStep[st.index];
		st.index += kImaIndex[delta];
		st.index = st.index < 0 ? 0 : st.index > 88 ? 88 : st.index;
		int diff = step >> 3;
		if (delta & 4) diff += step;
		if (delta & 2) diff += step >> 1;
		if (delta & 1) diff += step >> 2;
		st.pred += (delta & 8) ? -diff : diff;
		st.pred = st.pred < -32768 ? -32768 : st.pred > 32767 ? 32767 : st.pred;
		out[i] = (s16)st.pred;
	}
}

struct CachedSound
{
	s16* data = nullptr;
	u32 samples = 0, rate = 22050;
	u64 lastUse = 0;
};

static std::unordered_map<std::string, CachedSound> s_cache;
static u32 s_cacheBytes = 0;
static const u32 kCacheLimit = 6 * 1024 * 1024;

unsigned long audioCacheBytes() { return s_cacheBytes; }

static const int kFxChannels = 23;          // 0..22 effects and voices, 23 music (the DSP has 24)
static const int kMusicChannel = 23;

struct Channel
{
	ndspWaveBuf buf;
	std::string file;
	bool active = false;
	bool speech = false;
	u32 generation = 0;
	float volume = 0.0f;
	u64 started = 0;
};
static Channel s_channels[kFxChannels];
static u64 s_playOrder = 0;

// Music streaming
static const int kStreamBufs = 3;
static const u32 kStreamSamples = 16384;
static s16* s_streamData[kStreamBufs];
static ndspWaveBuf s_streamBuf[kStreamBufs];
static FILE* s_musicFile = nullptr;
static std::vector<std::string> s_playlist;
static size_t s_track = 0;
static bool s_musicAdpcm = false;
static u32 s_musicLeft = 0;
static AdpcmState s_musicState;
static float s_musicVolume = 0.35f;
static constexpr u32 kCaptureFrames = 160 * 256; // 1.25 s, aligned to DSP's 160-frame writes
static ndspWaveBuf s_capture = {};
static s16* s_captureData = nullptr;
static u32 s_captureRead = 0;

bool audioEnabled() { return s_enabled; }

// How often each sound file was started, and how often a sound found no free channel (tests read them)
static std::unordered_map<std::string, int> s_started;
static int s_denied = 0;
int audioStartedCount(const std::string& file)
{
	auto it = s_started.find(file);
	return it == s_started.end() ? 0 : it->second;
}
int audioDeniedCount() { return s_denied; }

bool audioInit(const char* dataDir)
{
	s_dataDir = dataDir;
	Result rc = ndspInit();
	if (R_FAILED(rc))
	{
		logf("audio: ndspInit failed (%08lX) - no DSP firmware? Dump it with DSP1 to /3ds/dspfirm.cdc", rc);
		return false;
	}
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	s_captureData = (s16*)malloc(kCaptureFrames * 2 * sizeof(s16));
	if (s_captureData)
	{
		memset(s_captureData, 0, kCaptureFrames * 2 * sizeof(s16));
		s_capture = {};
		s_capture.data_pcm16 = s_captureData;
		s_capture.nsamples = kCaptureFrames;
		s_captureRead = 0;
		ndspSetCapture(&s_capture);
	}
	for (int i = 0; i < kStreamBufs; i++)
		s_streamData[i] = (s16*)lockedLinearAlloc(kStreamSamples * 2);
	s_enabled = true;
	logf("audio: ready");
	return true;
}

// A session ending (loading a save): the decoded sounds go, so the next session doesn't load its own on top
void audioCacheClear()
{
	if (!s_enabled)
		return;
	for (int i = 0; i < kMusicChannel; i++)
	{
		ndspChnReset(i);
		s_channels[i].active = false;
	}
	for (auto& c : s_cache)
		lockedLinearFree(c.second.data);
	s_cache.clear();
	s_cacheBytes = 0;
}

void audioSelectFiles(const std::unordered_map<std::string, AudioSource>& files)
{
	if (files == s_files) return;
	audioMusicPlay({}, 0.0f);
	audioCacheClear();
	s_files = files;
}

void audioExit()
{
	if (!s_enabled)
		return;
	for (int i = 0; i <= kMusicChannel; i++)
		ndspChnReset(i);
	if (s_musicFile)
		fclose(s_musicFile);
	s_musicFile = nullptr;
	s_playlist.clear();
	for (auto& c : s_cache)
		lockedLinearFree(c.second.data);
	s_cache.clear();
	s_cacheBytes = 0;
	for (int i = 0; i < kStreamBufs; i++)
		lockedLinearFree(s_streamData[i]);
	ndspSetCapture(nullptr);
	free(s_captureData);
	s_captureData = nullptr;
	ndspExit();
	s_enabled = false;
	s_files.clear();
}

unsigned audioCaptureMono(short* out, unsigned capacity)
{
	if (!s_enabled || !s_captureData || !out || !capacity) return 0;
	// The DSP writes 160 interleaved stereo frames at a time and advances offset
	// only after copying. Keep one DSP block behind the writer while reading.
	u32 end = s_capture.offset;
	if (end >= kCaptureFrames) return 0;
	u32 available = (end + kCaptureFrames - s_captureRead) % kCaptureFrames;
	if (available <= 160) return 0;
	available -= 160;
	if (available > capacity * 2)
	{
		s_captureRead = (end + kCaptureFrames - capacity * 2 - 160) % kCaptureFrames;
		available = capacity * 2;
	}
	unsigned count = available / 2;
	for (unsigned i = 0; i < count; ++i)
	{
		u32 a = (s_captureRead + i * 2) % kCaptureFrames;
		u32 b = (a + 1) % kCaptureFrames;
		int mixed = (int)s_captureData[a * 2] + s_captureData[a * 2 + 1]
			+ s_captureData[b * 2] + s_captureData[b * 2 + 1];
		out[i] = (s16)(mixed / 4);
	}
	s_captureRead = (s_captureRead + count * 2) % kCaptureFrames;
	return count;
}

static bool inUse(const std::string& file)
{
	for (auto& c : s_channels)
		if (c.active && c.file == file && c.buf.status != NDSP_WBUF_DONE)
			return true;
	return false;
}

// Frees least recently used sounds that aren't playing until `incoming` more bytes fit
static void evict(u32 incoming)
{
	while (s_cacheBytes + incoming > kCacheLimit)
	{
		auto oldest = s_cache.end();
		for (auto it = s_cache.begin(); it != s_cache.end(); ++it)
			if (!inUse(it->first) && (oldest == s_cache.end() || it->second.lastUse < oldest->second.lastUse))
				oldest = it;
		if (oldest == s_cache.end())
			return;
		s_cacheBytes -= oldest->second.samples * 2;
		lockedLinearFree(oldest->second.data);
		s_cache.erase(oldest);
	}
}

static CachedSound* load(const std::string& file, const AudioSource* source)
{
	auto it = s_cache.find(file);
	if (it != s_cache.end())
	{
		it->second.lastUse = osGetTime();
		return &it->second;
	}
	MarkScope mark("sound read");
	std::string path = shardedPath(s_dataDir, "snd", file);
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
	{
		logf("audio: missing %s", file.c_str());
		monitorOnce(("snd:" + file).c_str(), "missing sound %s", file.c_str());
		return nullptr;
	}
	SoundHeader h;
	if (!soundHeader(f, h, source))
	{
		if (source) monitorOnce(("snd-integrity:" + file).c_str(), "invalid selected audio %s", file.c_str());
		fclose(f);
		return nullptr;
	}
	bool adpcm = memcmp(h.magic, "SND2", 4) == 0;
	evict(h.samples * 2);
	CachedSound s;
	s.samples = h.samples;
	s.rate = h.rate;
	s.data = (s16*)lockedLinearAlloc(h.samples * 2);
	if (!s.data)
	{
		fclose(f);
		monitorOnce(("snd:" + file).c_str(), "no memory for sound %s", file.c_str());
		return nullptr;
	}
	if (adpcm)
	{
		// Speech already needs its decoded PCM in linear memory. Decode from
		// small SD blocks rather than allocating a second clip-sized heap
		// buffer; fragmented exterior heaps could not fit even a 129 KB clip.
		u8 packed[4096];
		AdpcmState st;
		u32 decoded = 0;
		while (decoded < h.samples)
		{
			u32 samples = std::min<u32>(h.samples - decoded, sizeof(packed) * 2);
			size_t bytes = (samples + 1) / 2;
			size_t got = fread(packed, 1, bytes, f);
			// Preserve the documented legacy odd-sample encoding, whose last
			// byte was omitted. Header validation has already checked its size.
			if (!source && (samples & 1) && got + 1 == bytes && !ferror(f)) packed[got++] = 0;
			if (got != bytes)
			{
				fclose(f); lockedLinearFree(s.data);
				monitorOnce(("snd-read:" + file).c_str(), "short read for sound %s", file.c_str());
				return nullptr;
			}
			const u8* in = packed;
			adpcmDecode(st, in, s.data + decoded, samples);
			decoded += samples;
		}
	}
	else
		fread(s.data, 2, h.samples, f);
	fclose(f);
	DSP_FlushDataCache(s.data, h.samples * 2);
	s.lastUse = osGetTime();
	s_cacheBytes += h.samples * 2;
	CachedSound& slot = s_cache[file];
	slot = s;
	return &slot;
}

float audioDuration(const std::string& file)
{
	MarkScope mark("sound probe");
	const std::string selected = audioSelectedFile(file);
	if (selected.empty()) return 0.0f;
	std::string path = shardedPath(s_dataDir, "snd", selected);
	FILE* f = fopen(path.c_str(), "rb");
	if (!f)
		return 0.0f;
	SoundHeader h;
	bool ok = soundHeader(f, h, sourceFor(file, false));
	fclose(f);
	return ok ? (float)h.samples / h.rate : 0.0f;
}

static float s_fxScale = 1.0f, s_musicScale = 1.0f;

static void setMix(int ch, float volume, float pan)
{
	volume *= ch == kMusicChannel ? s_musicScale : s_fxScale;
	float mix[12] = {};
	mix[0] = volume * (pan > 0.0f ? 1.0f - pan : 1.0f);
	mix[1] = volume * (pan < 0.0f ? 1.0f + pan : 1.0f);
	ndspChnSetMix(ch, mix);
}

int audioPlay(const std::string& file, float volume, float pan, bool loop, float pitch, bool speech)
{
	const std::string selected = audioSelectedFile(file);
	if (selected.empty())
		return -1;
	if (!s_enabled)
	{
		if (!loop)
			s_started[file]++;               // no sound device (an emulator without the DSP firmware): the start still counts
		return -1;
	}
	CachedSound* s = load(selected, sourceFor(file, false));
	if (!s)
		return -1;
	int chosen = -1;
	for (int ch = 0; ch < kFxChannels; ch++)
	{
		const Channel& c = s_channels[ch];
		if (!c.active || c.buf.status == NDSP_WBUF_DONE) { chosen = ch; break; }
	}
	if (chosen < 0)
		for (int ch = 0; ch < kFxChannels; ch++)
		{
			const Channel& c = s_channels[ch];
			if (c.speech || c.buf.looping) continue;
			// A recent action takes a channel from the quietest older effect,
			// preferring the oldest when volumes tie. Never cut speech or loops.
			if (chosen < 0 || c.volume < s_channels[chosen].volume
				|| (c.volume == s_channels[chosen].volume && c.started < s_channels[chosen].started)) chosen = ch;
		}
	if (chosen >= 0)
	{
		Channel& c = s_channels[chosen];
		ndspChnReset(chosen);
		ndspChnSetInterp(chosen, NDSP_INTERP_LINEAR);
		ndspChnSetRate(chosen, (float)s->rate * pitch);
		ndspChnSetFormat(chosen, NDSP_FORMAT_MONO_PCM16);
		setMix(chosen, volume, pan);
		memset(&c.buf, 0, sizeof(c.buf));
		c.buf.data_vaddr = s->data;
		c.buf.nsamples = s->samples;
		c.buf.looping = loop;
		c.file = selected;
		c.active = true;
		c.speech = speech;
		c.volume = volume;
		c.started = ++s_playOrder;
		c.generation = (c.generation + 1) & 0x03ffffff;
		ndspChnWaveBufAdd(chosen, &c.buf);
		s_started[file]++;
		return (int)((c.generation << 5) | chosen);
	}
	s_denied++;
	monitorOnce(("nochannel:" + file).c_str(), "no free sound channel for %s", file.c_str());
	return -1;
}

int audioChannelSlot(int handle)
{
	if (!s_enabled || handle < 0) return -1;
	int ch = handle & 31;
	if (ch >= kFxChannels) return -1;
	const Channel& c = s_channels[ch];
	return c.active && c.generation == ((u32)handle >> 5) ? ch : -1;
}

bool audioPlaying(int handle)
{
	int ch = audioChannelSlot(handle);
	return ch >= 0 && s_channels[ch].buf.status != NDSP_WBUF_DONE;
}

float audioLoudness(int handle)
{
	if (!audioPlaying(handle))
		return 0.0f;
	int ch = audioChannelSlot(handle);
	const Channel& c = s_channels[ch];
	const s16* data = (const s16*)c.buf.data_vaddr;
	u32 n = c.buf.nsamples, pos = ndspChnGetSamplePos(ch);
	u32 end = pos + 512 < n ? pos + 512 : n;
	if (pos >= end)
		return 0.0f;
	float sum = 0.0f;
	for (u32 i = pos; i < end; i += 2)
	{
		float s = data[i] * (1.0f / 32768.0f);
		sum += s * s;
	}
	return sqrtf(sum / ((end - pos + 1) / 2));
}

void audioStop(int handle)
{
	int ch = audioChannelSlot(handle);
	if (ch < 0) return;
	ndspChnWaveBufClear(ch);
	s_channels[ch].active = false;
}

void audioSetMix(int handle, float volume, float pan)
{
	int ch = audioChannelSlot(handle);
	if (ch < 0) return;
	s_channels[ch].volume = volume;
	setMix(ch, volume, pan);
}

// ---- Music

// The rate the music channel was last told, and the open file's own (a channel reset puts it back to the
// DSP's 32728 Hz, and only opening a track sets it again): a stream whose two differ plays at the wrong speed
static u32 s_musicRateSet = 0, s_musicFileRate = 0;

static bool openTrack()
{
	if (s_playlist.empty())
		return false;
	MarkScope mark("music open");
	for (size_t tries = 0; tries < s_playlist.size(); tries++)
	{
		const std::string& logical = s_playlist[s_track % s_playlist.size()];
		const std::string selected = audioSelectedFile(logical, true);
		std::string path = s_dataDir + "/music/" + selected;
		s_track++;
		if (selected.empty()) continue;
		s_musicFile = fopen(path.c_str(), "rb");
		SoundHeader h;
		if (s_musicFile && soundHeader(s_musicFile, h, sourceFor(logical, true)))
		{
			logf("music: opened %s (%u Hz, %.1f s)", s_playlist[(s_track - 1) % s_playlist.size()].c_str(),
				(unsigned)h.rate, h.rate ? (float)h.samples / h.rate : 0.0f);
			ndspChnSetRate(kMusicChannel, (float)h.rate);
			s_musicRateSet = s_musicFileRate = h.rate;
			s_musicAdpcm = memcmp(h.magic, "SND2", 4) == 0;
			s_musicLeft = h.samples;
			s_musicState = AdpcmState();
			return true;
		}
		if (s_musicFile)
		{
			if (sourceFor(logical, true)) monitorOnce(("music-integrity:" + selected).c_str(), "invalid selected music %s", selected.c_str());
			fclose(s_musicFile);
		}
		s_musicFile = nullptr;
	}
	return false;
}

static bool fillStream(int i)
{
	MarkScope mark("music read");
	u32 got = 0;
	while (got < kStreamSamples)
	{
		if (!s_musicFile && !openTrack())
			return false;
		if (s_musicAdpcm)
		{
			u32 n = kStreamSamples - got < s_musicLeft ? kStreamSamples - got : s_musicLeft;
			// bytes still needed: a pending low nibble covers the first sample
			u32 bytes = (n + (s_musicState.low ? 0 : 1)) / 2;
			// Music streaming runs on the main thread. Keep this 8 KiB scratch
			// buffer off its small stack, including during nested initial loads.
			static u8 packed[kStreamSamples / 2 + 1];
			u32 read = fread(packed, 1, bytes, s_musicFile);
			if (read < bytes)
				n = read * 2 + (s_musicState.low ? 1 : 0) < n ? read * 2 + (s_musicState.low ? 1 : 0) : n;
			const u8* in = packed;
			adpcmDecode(s_musicState, in, s_streamData[i] + got, n);
			got += n;
			s_musicLeft -= n;
			if (s_musicLeft == 0 || read < bytes)
			{
				fclose(s_musicFile);
				s_musicFile = nullptr;
			}
			continue;
		}
		got += fread(s_streamData[i] + got, 2, kStreamSamples - got, s_musicFile);
		if (got < kStreamSamples)
		{
			fclose(s_musicFile);
			s_musicFile = nullptr;
		}
	}
	DSP_FlushDataCache(s_streamData[i], kStreamSamples * 2);
	memset(&s_streamBuf[i], 0, sizeof(ndspWaveBuf));
	s_streamBuf[i].data_vaddr = s_streamData[i];
	s_streamBuf[i].nsamples = kStreamSamples;
	if (s_musicRateSet != s_musicFileRate)
		monitorOnce("musicrate", "music channel at rate %u, its file at %u", (unsigned)s_musicRateSet, (unsigned)s_musicFileRate);
	ndspChnWaveBufAdd(kMusicChannel, &s_streamBuf[i]);
	return true;
}

void audioSetScales(float effects, float music)
{
	s_fxScale = effects;
	s_musicScale = music;
	if (s_enabled)
		setMix(kMusicChannel, s_musicVolume, 0.0f);
}

void audioMusicPlay(const std::vector<std::string>& files, float volume)
{
	s_playlist = files;
	s_track = 0;
	s_musicVolume = volume;
	// The reset puts the channel back to the DSP's own rate (32728 Hz); only opening a track sets the
	// file's (22050). A track left open mid-stream would carry on at the wrong rate (1.5x fast after a
	// few loads): close it so the first buffer opens the new one and sets its rate
	if (s_musicFile)
	{
		fclose(s_musicFile);
		s_musicFile = nullptr;
	}
	if (!s_enabled) return;
	ndspChnReset(kMusicChannel);
	for (auto& buffer : s_streamBuf) buffer.status = NDSP_WBUF_DONE;
	if (files.empty()) return;
	s_musicRateSet = 0;
	ndspChnSetInterp(kMusicChannel, NDSP_INTERP_LINEAR);
	ndspChnSetFormat(kMusicChannel, NDSP_FORMAT_MONO_PCM16);
	setMix(kMusicChannel, volume, 0.0f);
	for (int i = 0; i < kStreamBufs; i++)
		fillStream(i);
}

void audioUpdate()
{
	if (!s_enabled || s_playlist.empty())
		return;
	for (int i = 0; i < kStreamBufs; i++)
		if (s_streamBuf[i].status == NDSP_WBUF_DONE)
			fillStream(i);
}
