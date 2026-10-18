#include "remote_assist.h"
#include "player.h"
#include "log.h"
#include "frame_file_send.h"
#include "remote_touch.h"

#ifdef __3DS__
#include <arpa/inet.h>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <malloc.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
struct Config { in_addr host = {}; int port = 0; char token[65] = {}; bool configured = false, enabled = false, reverse = false; };
Config cfg;
bool loaded = false, stopped = false;
bool diagnosed = false, connected = false;
const char* failureStage = "not contacted";
unsigned long long nextPoll = 0;
unsigned long long reverseContact = 0;
unsigned long long reverseRetryAt = 0;
int reverseListener = -1;
int reversePeer = -1;
unsigned char reverseNonce[16] = {};
u32 reverseSequence = 0;
void* reverseSocMemory = nullptr;
bool reversePs = false;
struct PendingFile { char path[180], kind[8]; unsigned id; };
PendingFile reverseFiles[4] = {};
int reverseFileCount = 0;
FrameFileSend fileSend;
char fileResponse[768] = {};
unsigned char* reverseStream = nullptr;
size_t reverseStreamSize = 0;
const char* reverseStreamKind = "stream";
char reversePerf[384] = {};
unsigned long long perfUntil = 0;
u32 heldKeys = 0;
int heldFrames = 0;
unsigned long long padUntil = 0;
bool activeFrame = false;
u32 appliedKeys = 0;
float moveX = 0, moveY = 0, lookX = 0, lookY = 0;
RemoteTouch remoteTouch;
unsigned pendingId = 0;
char pendingResult[1024] = {};
constexpr int kEventCapacity = 64;
char events[kEventCapacity][96] = {};
int eventCount = 0, eventNext = 0;
constexpr const char* kConfig = "sdmc:/3ds/chaotic-mw3ds-integration/bug-it/receiver.cfg";
constexpr u32 kAllowed = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_START | KEY_DUP | KEY_DDOWN |
	KEY_DLEFT | KEY_DRIGHT | KEY_SELECT | KEY_ZL | KEY_ZR;

void addEvent(const char* message)
{
	snprintf(events[eventNext], sizeof(events[eventNext]), "%s", message);
	eventNext = (eventNext + 1) % kEventCapacity;
	if (eventCount < kEventCapacity) ++eventCount;
}

void loadConfig()
{
	if (loaded) return;
	loaded = true;
	FILE* file = fopen(kConfig, "r");
	if (!file) return;
	char host[32] = {}, line[160] = {}, token[80] = {};
	int port = 0;
	bool session = false, reverse = false;
	while (fgets(line, sizeof(line), file))
	{
		if (strncmp(line, "host=", 5) == 0) sscanf(line + 5, "%31[^\r\n]", host);
		else if (strncmp(line, "port=", 5) == 0) port = atoi(line + 5);
		else if (strncmp(line, "token=", 6) == 0) sscanf(line + 6, "%79[^\r\n]", token);
		else if (strcmp(line, "session=on\n") == 0 || strcmp(line, "session=on\r\n") == 0) session = true;
		else if (strcmp(line, "mode=reverse\n") == 0 || strcmp(line, "mode=reverse\r\n") == 0) reverse = true;
	}
	fclose(file);
	if (port < 1024 || port > 65535 || strlen(token) != 64 || inet_pton(AF_INET, host, &cfg.host) != 1) return;
	for (const char* p = token; *p; ++p)
		if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'))) return;
	u32 ip = ntohl(cfg.host.s_addr);
	if (!((ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8)) return;
	cfg.port = port;
	cfg.reverse = reverse;
	strcpy(cfg.token, token);
	cfg.configured = true;
	addEvent("Receiver settings found on SD.");
	// Consume the arm switch so a reboot never silently re-enables remote QA.
	// If SD writing fails, leave this boot disarmed too.
	if (session)
	{
		FILE* disarm = fopen(kConfig, "w");
		if (disarm)
		{
			bool written = fprintf(disarm, "host=%s\nport=%d\ntoken=%s\nsession=off\n%s", host, port, token,
				reverse ? "mode=reverse\n" : "") > 0;
			cfg.enabled = fclose(disarm) == 0 && written;
		}
	}
	logf("remote assist: configured %s, session %s", cfg.configured ? "yes" : "no", cfg.enabled ? "armed" : "off");
	addEvent(cfg.enabled ? "Remote QA armed for this boot." : "Remote QA off; manual reports available.");
}

bool waitSocket(int sock, bool write, unsigned long long deadline)
{
	while (osGetTime() < deadline)
	{
		fd_set set; FD_ZERO(&set); FD_SET(sock, &set);
		timeval tv = { 0, 200000 };
		int result = write ? select(sock + 1, nullptr, &set, nullptr, &tv)
			: select(sock + 1, &set, nullptr, nullptr, &tv);
		if (result > 0) return true;
		if (result < 0 && errno != EINTR && errno != EAGAIN) return false;
	}
	return false;
}
bool sendAll(int sock, const char* p, size_t n, unsigned long long deadline)
{
	while (n)
	{
		if (!waitSocket(sock, true, deadline)) return false;
		int count = send(sock, p, n, 0);
		if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS)) continue;
		if (count <= 0) return false;
		p += count; n -= count;
	}
	return true;
}

// Wait until the PC has consumed the body before closing the 3DS socket.
// Closing immediately after send() can reset this SOCU connection and discard
// the final bytes even though send() reported success.
bool finishReverseSend(int sock, unsigned long long deadline)
{
	if (shutdown(sock, SHUT_WR) < 0) return false;
	while (waitSocket(sock, false, deadline))
	{
		char ignored[16];
		int count = recv(sock, ignored, sizeof(ignored), 0);
		if (count == 0) return true; // the PC read the body and closed
		if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
		if (count < 0) return false;
	}
	return false;
}

void closeReversePeer()
{
	fileSend.reset();
	if (reversePeer >= 0) close(reversePeer);
	reversePeer = -1;
	reverseSequence = 0;
}

void closeReverse()
{
	remoteTouch.reset();
	closeReversePeer();
	if (reverseListener >= 0) close(reverseListener);
	reverseListener = -1;
	if (reverseSocMemory) { socExit(); free(reverseSocMemory); }
	reverseSocMemory = nullptr;
	if (reversePs) psExit();
	reversePs = false;
	free(reverseStream);
	reverseStream = nullptr;
	reverseStreamSize = 0;
	reversePerf[0] = 0;
	perfUntil = 0;
}

bool startReverse()
{
	if (reverseListener >= 0) return true;
	if (!cfg.reverse || !cfg.enabled || stopped) return false;
	if (osGetTime() < reverseRetryAt) return false;
	reverseRetryAt = osGetTime() + 3000;
	reverseSocMemory = memalign(0x1000, 0x40000);
	if (!reverseSocMemory) { failureStage = "socket memory"; return false; }
	Result result = socInit((u32*)reverseSocMemory, 0x40000);
	if (R_FAILED(result)) { failureStage = "soc init"; free(reverseSocMemory); reverseSocMemory = nullptr; return false; }
	if (R_FAILED(psInit())) { failureStage = "random service"; closeReverse(); return false; }
	reversePs = true;
	reverseListener = socket(AF_INET, SOCK_STREAM, 0);
	if (reverseListener < 0) { failureStage = "socket open"; closeReverse(); return false; }
	int reuse = 1;
	setsockopt(reverseListener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_port = htons((u16)cfg.port);
	in_addr mask = {}, broadcast = {};
	if (R_FAILED(SOCU_GetIPInfo(&address.sin_addr, &mask, &broadcast)))
	{
		failureStage = "Wi-Fi address";
		closeReverse();
		return false;
	}
	u32 localIp = ntohl(address.sin_addr.s_addr);
	if (!((localIp >> 24) == 10 || (localIp >> 20) == 0xAC1 || (localIp >> 16) == 0xC0A8))
	{
		failureStage = "private Wi-Fi";
		closeReverse();
		return false;
	}
	if (bind(reverseListener, (sockaddr*)&address, sizeof(address)) < 0 || listen(reverseListener, 2) < 0)
	{
		failureStage = "listen";
		closeReverse();
		return false;
	}
	fcntl(reverseListener, F_SETFL, fcntl(reverseListener, F_GETFL, 0) | O_NONBLOCK);
	reverseRetryAt = 0;
	addEvent("PC-initiated link listening on 3DS.");
	return true;
}

bool readReverseLine(int sock, char* line, size_t capacity, unsigned long long deadline)
{
	size_t used = 0;
	while (used < capacity - 1 && waitSocket(sock, false, deadline))
	{
		int n = recv(sock, line + used, 1, 0);
		if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
		if (n <= 0) return false;
		if (line[used++] == '\n') { line[used] = 0; return true; }
	}
	return false;
}

bool reverseMac(const unsigned char nonce[16], const char* action, unsigned char mac[32], u32 sequence = 0)
{
	unsigned char key[32] = {}, inner[64 + 16 + 4 + 160] = {}, outer[64 + 32] = {}, digest[32] = {};
	for (int i = 0; i < 32; ++i)
	{
		unsigned value = 0;
		if (sscanf(cfg.token + i * 2, "%2x", &value) != 1) return false;
		key[i] = (unsigned char)value;
	}
	size_t actionSize = strlen(action);
	if (actionSize > 160) return false;
	for (int i = 0; i < 64; ++i)
	{
		inner[i] = (i < 32 ? key[i] : 0) ^ 0x36;
		outer[i] = (i < 32 ? key[i] : 0) ^ 0x5c;
	}
	memcpy(inner + 64, nonce, 16);
	size_t suffix = sequence ? 4 : 0;
	if (sequence)
	{
		inner[80] = (u8)sequence;
		inner[81] = (u8)(sequence >> 8);
		inner[82] = (u8)(sequence >> 16);
		inner[83] = (u8)(sequence >> 24);
	}
	memcpy(inner + 80 + suffix, action, actionSize);
	if (R_FAILED(FSUSER_UpdateSha256Context(inner, 80 + suffix + actionSize, digest))) return false;
	memcpy(outer + 64, digest, 32);
	return R_SUCCEEDED(FSUSER_UpdateSha256Context(outer, sizeof(outer), mac));
}

struct SocketFileIo : FrameFileIo {
	int sock;
	explicit SocketFileIo(int value) : sock(value) {}
	uint64_t timeMs() override { return osGetTime(); }
	int write(const char* data, size_t size) override
	{
		int result = send(sock, data, size, 0);
		if (result < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
		if (result > 0) reverseContact = osGetTime();
		return result > 0 ? result : -1;
	}
	bool finishWrite() override { return shutdown(sock, SHUT_WR) == 0; }
	int acknowledge() override
	{
		char ignored[16]; int count = recv(sock, ignored, sizeof(ignored), 0);
		if (!count) return 1;
		if (count < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) return -1;
		return 0;
	}
};

bool pumpFile(char* response, size_t capacity)
{
	SocketFileIo io(reversePeer);
	auto state = fileSend.tick(io);
	if (state == FrameFileSend::Result::Pending) return false;
	closeReversePeer();
	if (state == FrameFileSend::Result::Failed) return false; // retain the queued file for retry
	for (int i = 1; i < reverseFileCount; ++i) reverseFiles[i - 1] = reverseFiles[i];
	--reverseFileCount;
	reverseContact = osGetTime(); connected = true;
	if (!fileResponse[0]) return false;
	if (strlen(fileResponse) >= capacity) return false;
	strcpy(response, fileResponse); fileResponse[0] = 0;
	return true;
}

bool reverseExchange(char* response, size_t capacity)
{
	if (fileSend.active()) return pumpFile(response, capacity);
	if (!startReverse()) return false;
	unsigned long long deadline = osGetTime() + 1500;
	if (reversePeer < 0)
	{
		sockaddr_in peer = {};
		socklen_t peerSize = sizeof(peer);
		int sock = accept(reverseListener, (sockaddr*)&peer, &peerSize);
		if (sock < 0) return false;
		// A copied receiver folder can move to another PC on the private LAN.
		// Reject public peers before reading even the greeting.
		u32 peerIp = ntohl(peer.sin_addr.s_addr);
		bool privatePeer = (peerIp >> 24) == 10 || (peerIp >> 20) == 0xAC1 || (peerIp >> 16) == 0xC0A8;
		if (peer.sin_family != AF_INET || !privatePeer) { close(sock); return false; }
		reversePeer = sock;
		int noDelay = 1;
		setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &noDelay, sizeof(noDelay));
		char hello[32] = {};
		if (!readReverseLine(sock, hello, sizeof(hello), deadline) || strcmp(hello, "MW3DS1 HELLO\n")
			|| R_FAILED(PS_GenerateRandomBytes(reverseNonce, sizeof(reverseNonce))))
		{
			closeReversePeer();
			return false;
		}
		unsigned char serverMac[32] = {};
		if (!reverseMac(reverseNonce, "server\n", serverMac)) { closeReversePeer(); return false; }
		char challenge[128] = "MW3DS1 CHALLENGE ";
		for (int i = 0; i < 16; ++i) snprintf(challenge + 17 + i * 2, 3, "%02x", reverseNonce[i]);
		strcat(challenge, " ");
		for (int i = 0; i < 32; ++i) snprintf(challenge + 50 + i * 2, 3, "%02x", serverMac[i]);
		strcat(challenge, "\n");
		if (!sendAll(sock, challenge, strlen(challenge), deadline)) { closeReversePeer(); return false; }
	}
	else
	{
		// A persistent PC has already paired. Never block a render frame while
		// waiting for its next request; accept it on a later poll instead.
		fd_set ready; FD_ZERO(&ready); FD_SET(reversePeer, &ready);
		timeval immediate = { 0, 0 };
		int available = select(reversePeer + 1, &ready, nullptr, nullptr, &immediate);
		if (available == 0) return false;
		if (available < 0) { closeReversePeer(); return false; }
	}
	int sock = reversePeer;
	char requestLine[256] = {};
	if (!readReverseLine(sock, requestLine, sizeof(requestLine), deadline)) { closeReversePeer(); return false; }
	char givenMac[65] = {}, kind[16] = {}, payload[128] = {};
	unsigned id = 0;
	bool valid = sscanf(requestLine, "MW3DS1 %64s %u %15s %127[^\r\n]", givenMac, &id, kind, payload) == 4;
	char action[160];
	int actionSize = snprintf(action, sizeof(action), "%u %s %s\n", id, kind, payload);
	unsigned char expectedMac[32] = {};
	valid = valid && actionSize > 0 && actionSize < (int)sizeof(action)
		&& reverseMac(reverseNonce, action, expectedMac, reverseSequence);
	unsigned mismatch = 0;
	for (int i = 0; i < 32; ++i)
	{
		char pair[3];
		snprintf(pair, sizeof(pair), "%02x", expectedMac[i]);
		mismatch |= (unsigned)(givenMac[i * 2] ^ pair[0]) | (unsigned)(givenMac[i * 2 + 1] ^ pair[1]);
	}
	if (!valid || mismatch || givenMac[64] || id > 1000000000U)
	{
		closeReversePeer();
		return false;
	}
	if (!id && !strcmp(kind, "perf") && !strcmp(payload, "-")) perfUntil = osGetTime() + 5000;
	const char* outgoingKind = "none";
	unsigned outgoingId = 0;
	const char* outgoingData = nullptr;
	size_t outgoingSize = 0;
	FILE* outgoingFile = nullptr;
	int outgoing = 0;
	if (pendingId)
	{
		outgoingKind = "result";
		outgoingId = pendingId;
		outgoingData = pendingResult;
		outgoingSize = strlen(pendingResult);
		outgoing = 1;
	}
	else if (reverseFileCount)
	{
		PendingFile& file = reverseFiles[0];
		long limit = strcmp(file.kind, "shot") == 0 ? 600000 : 65536;
		outgoingFile = fopen(file.path, "rb");
		if (outgoingFile && fseek(outgoingFile, 0, SEEK_END) == 0)
		{
			long bytes = ftell(outgoingFile);
			if (bytes > 0 && bytes <= limit && fseek(outgoingFile, 0, SEEK_SET) == 0)
			{
				outgoingKind = file.kind;
				outgoingId = file.id;
				outgoingSize = (size_t)bytes;
				outgoing = 2;
			}
		}
		if (outgoing != 2)
		{
			if (outgoingFile) { fclose(outgoingFile); outgoingFile = nullptr; }
			addEvent("Queued PC file is unavailable; copy it from SD.");
			if (file.id) { pendingId = file.id; strcpy(pendingResult, "screenshot saved on SD; PC file unavailable"); }
			for (int i = 1; i < reverseFileCount; ++i) reverseFiles[i - 1] = reverseFiles[i];
			--reverseFileCount;
		}
	}
	else if (reversePerf[0])
	{
		outgoingKind = "perf";
		outgoingData = reversePerf;
		outgoingSize = strlen(reversePerf);
		outgoing = 4;
	}
	else if (reverseStream)
	{
		outgoingKind = reverseStreamKind;
		outgoingData = (const char*)reverseStream;
		outgoingSize = reverseStreamSize;
		outgoing = 3;
	}
	// Full SD captures may take longer than a controller exchange on 3DS Wi-Fi.
	if (outgoing == 2) deadline = osGetTime() + 5000;
	else if (outgoing == 3) deadline = osGetTime() + 2500;
	char header[96];
	int headerSize = snprintf(header, sizeof(header), "MW3DS1 %s %u %lu\n", outgoingKind, outgoingId, (unsigned long)outgoingSize);
	if (outgoing == 2)
	{
		int flags = fcntl(sock, F_GETFL, 0);
		if (headerSize <= 0 || headerSize >= (int)sizeof(header)
			|| flags < 0 || fcntl(sock, F_SETFL, flags | O_NONBLOCK) < 0
			|| !fileSend.start(outgoingFile, header, outgoingSize, osGetTime()))
		{ fclose(outgoingFile); closeReversePeer(); return false; }
		fileResponse[0] = 0;
		if (strcmp(kind, "none"))
			snprintf(fileResponse, sizeof(fileResponse), "HTTP/1.0 200 OK\r\n\r\n%u\n%s\n%s\n", id, kind, payload);
		return pumpFile(response, capacity);
	}
	bool ok = headerSize > 0 && headerSize < (int)sizeof(header)
		&& sendAll(sock, header, headerSize, deadline);
	if (ok && outgoingData && outgoingSize) ok = sendAll(sock, outgoingData, outgoingSize, deadline);
	if (ok && outgoingFile)
	{
		char chunk[2048];
		size_t remaining = outgoingSize;
		while (ok && remaining)
		{
			size_t n = fread(chunk, 1, remaining < sizeof(chunk) ? remaining : sizeof(chunk), outgoingFile);
			if (!n) { ok = false; break; }
			ok = sendAll(sock, chunk, n, deadline);
			remaining -= n;
		}
	}
	if (outgoingFile) fclose(outgoingFile);
	// Results and full captures keep the old close/ack exchange so they are
	// never discarded before the PC has received them. Disposable previews and
	// idle polls reuse the authenticated socket on the next game frame.
	bool closeAfter = outgoing == 1 || outgoing == 2 || reverseSequence == 0xFFFFFFFFu;
	if (ok && closeAfter) ok = finishReverseSend(sock, deadline + 1000);
	if (!ok || closeAfter) closeReversePeer();
	else ++reverseSequence;
	if (!ok) return false;
	if (outgoing == 1) pendingId = 0;
	else if (outgoing == 4) reversePerf[0] = 0;
	else if (outgoing == 2)
	{
		for (int i = 1; i < reverseFileCount; ++i) reverseFiles[i - 1] = reverseFiles[i];
		--reverseFileCount;
	}
	else if (outgoing == 3)
	{
		free(reverseStream);
		reverseStream = nullptr;
		reverseStreamSize = 0;
	}
	reverseContact = osGetTime();
	connected = true;
	if (!strcmp(kind, "none")) return false;
	int written = snprintf(response, capacity, "HTTP/1.0 200 OK\r\n\r\n%u\n%s\n%s\n", id, kind, payload);
	return written > 0 && (size_t)written < capacity;
}

// Every request has a short timeout. Responses are deliberately small except
// uploads, which are streamed from SD rather than copied into game RAM.
bool request(const char* method, const char* path, const char* type, unsigned id,
	const char* data, size_t size, FILE* file, char* reply, size_t capacity,
	unsigned timeoutMs = 5000)
{
	loadConfig();
	if (!cfg.configured) return false;
	void* memory = memalign(0x1000, 0x40000);
	if (!memory) return false;
	bool ok = false;
	unsigned long long deadline = osGetTime() + timeoutMs;
	const char* stage = "soc init";
	Result socResult = socInit((u32*)memory, 0x40000);
	if (R_SUCCEEDED(socResult))
	{
		stage = "socket open";
		int sock = socket(AF_INET, SOCK_STREAM, 0);
		if (sock >= 0)
		{
			fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);
			sockaddr_in peer = {};
			peer.sin_family = AF_INET;
			peer.sin_port = htons((u16)cfg.port);
			peer.sin_addr = cfg.host;
			stage = "connect";
			int connection = connect(sock, (sockaddr*)&peer, sizeof(peer));
			if (connection == 0 || errno == EINPROGRESS || errno == EALREADY || errno == EISCONN)
			{
				// On libctru SO_ERROR can remain EINPROGRESS even after a
				// nonblocking connect becomes writable. A real send establishes
				// whether the peer is usable; never gate it on SO_ERROR.
				stage = "connect wait";
				if (connection == 0 || waitSocket(sock, true, deadline))
				{
					char header[384];
					int length = snprintf(header, sizeof(header), "%s %s HTTP/1.0\r\nHost: mw3ds-lan\r\nX-MW3DS-Token: %s\r\nX-MW3DS-Type: %s\r\nX-MW3DS-ID: %u\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
						method, path, cfg.token, type ? type : "", id, (unsigned long)size);
					stage = "send header";
					ok = length > 0 && length < (int)sizeof(header) && sendAll(sock, header, length, deadline);
					stage = "send body";
					if (ok && data && size) ok = sendAll(sock, data, size, deadline);
					char chunk[1024];
					while (ok && file && !feof(file))
					{
						size_t n = fread(chunk, 1, sizeof(chunk), file);
						if (!n) break;
						ok = sendAll(sock, chunk, n, deadline);
					}
					stage = "receive reply";
					if (ok && reply && capacity > 1)
					{
						size_t used = 0;
						while (used < capacity - 1 && waitSocket(sock, false, deadline))
						{
							int n = recv(sock, reply + used, capacity - 1 - used, 0);
							if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
							if (n <= 0) break;
							used += n;
						}
						reply[used] = 0;
						ok = used > 0;
					}
				}
			}
			close(sock);
		}
		socExit();
	}
	if (ok && reply && strncmp(reply, "HTTP/1.0 200", 12) != 0 && strncmp(reply, "HTTP/1.0 201", 12) != 0)
	{
		ok = false;
		stage = "receiver rejected";
	}
	bool wasConnected = connected;
	const char* previousFailure = failureStage;
	connected = ok;
	if (!ok)
	{
		failureStage = stage;
		if (wasConnected || strcmp(previousFailure, stage) != 0)
		{
			char message[96];
			snprintf(message, sizeof(message), "PC request failed: %s", stage);
			addEvent(message);
		}
		if (!diagnosed)
		{
			logf("remote assist: %s failed (soc %08lx, errno %d)", stage, (unsigned long)socResult, errno);
			diagnosed = true;
		}
	}
	else
	{
		diagnosed = false;
		if (!wasConnected) addEvent("PC connection active.");
	}
	free(memory);
	return ok;
}
}

bool remoteAssistEnabled() { loadConfig(); return cfg.enabled && !stopped; }
bool remoteAssistConfigured() { loadConfig(); return cfg.configured; }
bool remoteAssistReverse() { loadConfig(); return cfg.configured && cfg.reverse; }

int remoteAssistLinkState()
{
	loadConfig();
	if (!cfg.configured || !cfg.enabled) return 0;
	if (cfg.reverse && connected && osGetTime() - reverseContact > 8000) connected = false;
	if (stopped || (strcmp(failureStage, "not contacted") != 0 && !connected)) return 3;
	return connected ? 2 : 1;
}

const char* remoteAssistStatus()
{
	loadConfig();
	if (!cfg.configured) return "PC receiver not configured on SD. See Remote Assist setup.";
	if (stopped) return "Remote QA stopped with START+SELECT.";
	if (cfg.reverse && connected && osGetTime() - reverseContact > 8000) connected = false;
	if (cfg.reverse && connected) return "Paired PC connected to this 3DS.";
	if (cfg.reverse && cfg.enabled) return reverseListener >= 0 ? "3DS waiting for paired PC." : "3DS link starting; check Wi-Fi.";
	if (connected) return cfg.enabled ? "PC connected; remote QA armed." : "PC connected; remote QA off.";
	if (strcmp(failureStage, "not contacted") != 0)
	{
		static char status[96];
		snprintf(status, sizeof(status), "PC receiver unavailable (%s). Check PC viewer.", failureStage);
		return status;
	}
	return cfg.enabled ? "PC configured; remote QA armed, awaiting connection." : "PC configured; remote QA off.";
}

bool remoteAssistServer(char* out, size_t capacity)
{
	loadConfig();
	if (!out || !capacity) return false;
	if (!cfg.configured) { out[0] = 0; return false; }
	if (cfg.reverse)
	{
		in_addr address = {}, mask = {}, broadcast = {};
		if (!startReverse() || R_FAILED(SOCU_GetIPInfo(&address, &mask, &broadcast)))
		{
			out[0] = 0;
			return false;
		}
		char ip[INET_ADDRSTRLEN] = {};
		if (!inet_ntop(AF_INET, &address, ip, sizeof(ip))) return false;
		int n = snprintf(out, capacity, "%s:%d", ip, cfg.port);
		return n > 0 && (size_t)n < capacity;
	}
	char address[INET_ADDRSTRLEN] = {};
	if (!inet_ntop(AF_INET, &cfg.host, address, sizeof(address))) return false;
	int n = snprintf(out, capacity, "%s:%d", address, cfg.port);
	return n > 0 && (size_t)n < capacity;
}

int remoteAssistEventCount() { loadConfig(); return eventCount; }
const char* remoteAssistEvent(int index)
{
	loadConfig();
	if (index < 0 || index >= eventCount) return "";
	return events[(eventNext - eventCount + index + kEventCapacity) % kEventCapacity];
}

void remoteAssistRecordLocalConsole(const char* command)
{
	loadConfig();
	if (!command || !*command) return;
	char event[96];
	snprintf(event, sizeof(event), "3DS console: %.76s", command);
	addEvent(event);
}

bool remoteAssistSetHost(const char* host)
{
	loadConfig();
	if (!cfg.configured || !host) return false;
	in_addr address = {};
	if (inet_pton(AF_INET, host, &address) != 1) return false;
	u32 ip = ntohl(address.s_addr);
	if (!((ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8)) return false;
	FILE* file = fopen(kConfig, "w");
	if (!file) return false;
	bool written = fprintf(file, "host=%s\nport=%d\ntoken=%s\nsession=off\n%s", host, cfg.port, cfg.token,
		cfg.reverse ? "mode=reverse\n" : "") > 0;
	if (fclose(file) != 0 || !written) return false;
	cfg.host = address;
	connected = false;
	failureStage = "not contacted";
	addEvent("PC address changed on SD.");
	return true;
}

bool remoteAssistSetEnabled(bool enabled)
{
	loadConfig();
	if (!cfg.configured) return false;
	char host[INET_ADDRSTRLEN] = {};
	if (!inet_ntop(AF_INET, &cfg.host, host, sizeof(host))) return false;
	// Keep the SD switch consumed: a reboot must still start with remote QA off.
	FILE* file = fopen(kConfig, "w");
	if (!file) return false;
	bool written = fprintf(file, "host=%s\nport=%d\ntoken=%s\nsession=off\n%s", host, cfg.port, cfg.token,
		cfg.reverse ? "mode=reverse\n" : "") > 0;
	if (fclose(file) != 0 || !written) return false;
	cfg.enabled = enabled;
	stopped = false;
	connected = false;
	failureStage = "not contacted";
	nextPoll = 0;
	reverseRetryAt = 0;
	heldFrames = 0;
	padUntil = 0;
	if (!enabled && cfg.reverse) closeReverse();
	addEvent(enabled ? "PC link enabled on 3DS." : "PC link disabled on 3DS.");
	return true;
}

bool remoteAssistTestConnection()
{
	loadConfig();
	if (cfg.reverse)
	{
		bool ready = startReverse();
		addEvent(ready ? "3DS waiting for paired PC." : "3DS link could not start.");
		return ready && connected;
	}
	char reply[64] = {};
	bool ok = request("GET", "/ping", "", 0, nullptr, 0, nullptr, reply, sizeof(reply), 2000);
	addEvent(ok ? "Connection test passed." : "Connection test failed.");
	return ok;
}

void remoteAssistResult(unsigned id, const char* result)
{
	if (!id || !remoteAssistEnabled()) return;
	pendingId = id;
	snprintf(pendingResult, sizeof(pendingResult), "%s", result ? result : "done");
	const char* summary = result ? result : "done";
	if (summary[0] == '>')
	{
		const char* next = strchr(summary, '\n');
		if (next && next[1]) summary = next + 1;
	}
	char line[65] = {};
	int n = 0;
	while (summary[n] && summary[n] != '\n' && summary[n] != '\r' && n < 64)
	{
		line[n] = summary[n];
		++n;
	}
	char event[96];
	snprintf(event, sizeof(event), "PC #%u: %s", id, line[0] ? line : "done");
	addEvent(event);
}

bool remoteAssistUpload(const char* path, const char* kind, unsigned id)
{
	loadConfig();
	if (cfg.reverse)
	{
		if (!cfg.enabled || stopped || !path || !kind || reverseFileCount >= 4 || strlen(path) >= sizeof(reverseFiles[0].path)
			|| (strcmp(kind, "shot") && strcmp(kind, "report"))) return false;
		FILE* check = fopen(path, "rb");
		if (!check) return false;
		bool valid = fseek(check, 0, SEEK_END) == 0;
		long bytes = valid ? ftell(check) : -1;
		fclose(check);
		long limit = strcmp(kind, "shot") == 0 ? 600000 : 65536;
		if (bytes < 1 || bytes > limit) return false;
		PendingFile& item = reverseFiles[reverseFileCount++];
		snprintf(item.path, sizeof(item.path), "%s", path);
		snprintf(item.kind, sizeof(item.kind), "%s", kind);
		item.id = id;
		return true;
	}
	FILE* file = fopen(path, "rb");
	if (!file) return false;
	bool ok = false;
	if (fseek(file, 0, SEEK_END) == 0)
	{
		long bytes = ftell(file);
		long limit = kind && strcmp(kind, "shot") == 0 ? 600000 : 65536;
		if (bytes > 0 && bytes <= limit)
		{
			rewind(file);
			char reply[64] = {};
			ok = request("POST", "/upload", kind, id, nullptr, (size_t)bytes, file, reply, sizeof(reply));
		}
	}
	fclose(file);
	return ok;
}

bool remoteAssistUploadBuffer(const unsigned char* data, size_t size, const char* kind)
{
	if (!data || !size || size > 180000 || !remoteAssistEnabled()) return false;
	if (cfg.reverse)
	{
		if (strcmp(kind, "stream") && strcmp(kind, "streamz") && strcmp(kind, "streamav")) return false;
		unsigned char* copy = (unsigned char*)malloc(size);
		if (!copy) return false;
		memcpy(copy, data, size);
		free(reverseStream);
		reverseStream = copy;
		reverseStreamSize = size;
		reverseStreamKind = strcmp(kind, "streamav") == 0 ? "streamav" : strcmp(kind, "streamz") == 0 ? "streamz" : "stream";
		return true;
	}
	char reply[64] = {};
	return request("POST", "/upload", kind, 0, (const char*)data, size, nullptr,
		reply, sizeof(reply), 1800);
}

void remoteAssistPoll(unsigned long long nowMs, RemoteAssistAction* action)
{
	if (!action) return;
	*action = RemoteAssistAction();
	if (!remoteAssistEnabled() || nowMs < nextPoll) return;
	nextPoll = nowMs + (cfg.reverse ? 20 : 500);
	if (!cfg.reverse && pendingId)
	{
		char reply[64] = {};
		if (request("POST", "/result", "text", pendingId, pendingResult, strlen(pendingResult), nullptr, reply, sizeof(reply), 1200))
			pendingId = 0;
		else nextPoll = nowMs + 20000;
		return;
	}
	char response[768] = {};
	if (cfg.reverse ? !reverseExchange(response, sizeof(response))
		: !request("GET", "/next", "", 0, nullptr, 0, nullptr, response, sizeof(response), 1200))
	{
		if (!cfg.reverse) nextPoll = nowMs + 20000;
		return;
	}
	char* body = strstr(response, "\r\n\r\n");
	if (!body) return;
	body += 4;
	unsigned id = 0;
	char kind[16] = {}, payload[128] = {};
	if (sscanf(body, "%u\n%15[^\n]\n%127[^\n]", &id, kind, payload) < 2) return;
	action->id = id;
	if (id && strcmp(kind, "console") == 0 && strlen(payload) < sizeof(action->text))
	{
		action->kind = RemoteAssistAction::CONSOLE;
		strcpy(action->text, payload);
		char event[96];
		snprintf(event, sizeof(event), "PC command #%u: %.70s", id, payload);
		addEvent(event);
	}
	else if ((id && strcmp(kind, "input") == 0) || (!id && strcmp(kind, "pad") == 0))
	{
		unsigned keys = 0; int frames = 0;
		float mx = 0, my = 0, lx = 0, ly = 0;
		int fields = sscanf(payload, "%x %d %f %f %f %f", &keys, &frames, &mx, &my, &lx, &ly);
		if ((fields == 2 || fields == 6) && !(keys & ~kAllowed) && frames >= 1 && frames <= 30
			&& std::isfinite(mx) && std::isfinite(my) && std::isfinite(lx) && std::isfinite(ly)
			&& fabsf(mx) <= 1 && fabsf(my) <= 1 && fabsf(lx) <= 1 && fabsf(ly) <= 1)
		{
			action->kind = RemoteAssistAction::INPUT;
			action->keys = keys;
			action->frames = frames;
			action->moveX = moveX = mx;
			action->moveY = moveY = my;
			action->lookX = lookX = lx;
			action->lookY = lookY = ly;
			heldKeys = keys;
			// Controller packets expire by wall time, not game frames. A slow
			// exterior must not keep moving for seconds after Chrome loses focus.
			padUntil = id ? 0 : osGetTime() + 900;
			heldFrames = id ? frames : 1000;
		}
	}
	else if (id && strcmp(kind, "shot") == 0) action->kind = RemoteAssistAction::SCREENSHOT;
	else if (id && strcmp(kind, "report") == 0) action->kind = RemoteAssistAction::REPORT;
	else if (!id && strcmp(kind, "touch") == 0 && remoteTouch.receive(payload, osGetTime()))
		action->kind = RemoteAssistAction::TOUCH;
	else if (!id && strcmp(kind, "stream") == 0) action->kind = RemoteAssistAction::STREAM;
	if (action->kind == RemoteAssistAction::NONE && id) remoteAssistResult(id, "rejected invalid action");
}

void remoteAssistKeys(u32 physicalDown, u32 physicalHeld, u32* down, u32* held, u32* up)
{
	activeFrame = false;
	if (padUntil && osGetTime() >= padUntil) { heldFrames = 0; padUntil = 0; }
	if ((physicalHeld & (KEY_START | KEY_SELECT)) == (KEY_START | KEY_SELECT))
	{
		stopped = true;
		if (cfg.reverse) closeReverse();
		heldFrames = 0;
		*down &= ~(KEY_START | KEY_SELECT);
		*held &= ~(KEY_START | KEY_SELECT);
		*up &= ~(KEY_START | KEY_SELECT);
	}
	if (physicalDown || physicalHeld || !remoteAssistEnabled()) { heldFrames = 0; padUntil = 0; }
	u32 wanted = heldFrames > 0 ? heldKeys : 0;
	*down |= wanted & ~appliedKeys;
	*up |= appliedKeys & ~wanted & ~(physicalDown | physicalHeld);
	*held |= wanted;
	appliedKeys = wanted;
	activeFrame = heldFrames > 0 && !(physicalDown || physicalHeld);
	if (heldFrames > 0) --heldFrames;
}

void remoteAssistShutdown() { closeReverse(); }

void remoteAssistTiming(float fps, float workMs, float cpuMs, float gpuMs, unsigned linearFreeKb, unsigned heapUsedKb)
{
	if (!remoteAssistEnabled() || !cfg.reverse || osGetTime() >= perfUntil || !std::isfinite(fps) || fps <= 0
		|| !std::isfinite(workMs) || workMs < 0 || !std::isfinite(cpuMs) || cpuMs < 0
		|| !std::isfinite(gpuMs) || gpuMs < 0) return;
	snprintf(reversePerf, sizeof(reversePerf),
		"{\"fps\":%.2f,\"frameMs\":%.2f,\"workMs\":%.2f,\"cpuMs\":%.2f,\"gpuMs\":%.2f,"
		"\"linearFreeKb\":%u,\"heapUsedKb\":%u,\"timestampMs\":%llu}",
		fps, 1000.0f / fps, workMs, cpuMs, gpuMs, linearFreeKb, heapUsedKb, osGetTime());
}

void remoteAssistTouch(u32 physicalHeld, touchPosition* position, bool* touching)
{
	if (!position || !touching) return;
	int x, y;
	if (remoteTouch.sample(osGetTime(), physicalHeld != 0, remoteAssistEnabled(), &x, &y))
	{
		position->px = x; position->py = y; *touching = true;
	}
}

void remoteAssistPlayerInput(PlayerInput* input)
{
	if (!activeFrame || !input) return;
	// A real circle pad or C-stick motion wins over the queued QA motion.
	if (fabsf(input->moveX) < 0.1f && fabsf(input->moveY) < 0.1f)
	{
		input->moveX = moveX;
		input->moveY = moveY;
	}
	if (fabsf(input->lookX) < 0.1f && fabsf(input->lookY) < 0.1f)
	{
		input->lookX = lookX;
		input->lookY = lookY;
	}
}

#else
bool remoteAssistEnabled() { return false; }
bool remoteAssistConfigured() { return false; }
bool remoteAssistReverse() { return false; }
int remoteAssistLinkState() { return 0; }
const char* remoteAssistStatus() { return "PC receiver unavailable in native test."; }
bool remoteAssistServer(char* out, size_t capacity) { if (out && capacity) out[0] = 0; return false; }
bool remoteAssistSetHost(const char*) { return false; }
bool remoteAssistSetEnabled(bool) { return false; }
bool remoteAssistTestConnection() { return false; }
int remoteAssistEventCount() { return 0; }
const char* remoteAssistEvent(int) { return ""; }
void remoteAssistRecordLocalConsole(const char*) {}
void remoteAssistShutdown() {}
void remoteAssistTiming(float, float, float, float, unsigned, unsigned) {}
void remoteAssistTouch(u32, touchPosition*, bool*) {}
void remoteAssistPoll(unsigned long long, RemoteAssistAction* action) { if (action) *action = RemoteAssistAction(); }
void remoteAssistResult(unsigned, const char*) {}
bool remoteAssistUpload(const char*, const char*, unsigned) { return false; }
bool remoteAssistUploadBuffer(const unsigned char*, size_t, const char*) { return false; }
void remoteAssistKeys(u32, u32, u32*, u32*, u32*) {}
void remoteAssistPlayerInput(PlayerInput*) {}
#endif
