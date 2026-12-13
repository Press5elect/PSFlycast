/*
	PSFlyCast - the updater's test: what ps5_update.cpp uses of the rest of the front end, and a
	stand-in for GitHub (its releases list and the ZIPs' downloads, from a folder).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ps5_frontend.h"
#include "ps5_diag.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

namespace mock
{
std::mutex lock;
int status = 200;			// what the releases list answers
std::string releases;		// and its body
std::string server;			// the folder the ZIPs are downloaded from (by their names)
int gets = 0, downloads = 0;
std::vector<std::string> marks;
}

namespace ps5
{
std::string rootDir;

Options& options()
{
	static Options o;
	return o;
}

namespace diag
{
void mark(const char *format, ...)
{
	char line[2048];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	std::lock_guard<std::mutex> hold(mock::lock);
	mock::marks.push_back(line);
	if (getenv("UPDATE_TEST_VERBOSE") != nullptr)
		fprintf(stderr, "    [mark] %s\n", line);
}
}

namespace net
{
int get(const std::string& url, std::vector<uint8_t>& out, unsigned)
{
	std::lock_guard<std::mutex> hold(mock::lock);
	mock::gets++;
	if (url.rfind("https://api.github.com/repos/Press5elect/PSFlycast/releases", 0) != 0)
		return 404;
	out.assign(mock::releases.begin(), mock::releases.end());
	return mock::status;
}

// https://github.com/<anything>/<name>: <server>/<name>, a megabyte at a time, as the console's
// client hands it over.
int download(const std::string& url, const std::string& file, const std::function<bool(uint64_t)>& progress)
{
	std::string from;
	{
		std::lock_guard<std::mutex> hold(mock::lock);
		mock::downloads++;
		from = mock::server + "/" + url.substr(url.rfind('/') + 1);
	}
	FILE *in = fopen(from.c_str(), "rb");
	if (in == nullptr)
		return 404;
	FILE *out = fopen(file.c_str(), "wb");
	if (out == nullptr)
	{
		fclose(in);
		return -1;
	}
	std::vector<char> buffer(1 << 20);
	uint64_t done = 0;
	size_t n;
	bool stopped = false;
	while ((n = fread(buffer.data(), 1, buffer.size(), in)) > 0)
	{
		fwrite(buffer.data(), 1, n, out);
		done += n;
		if (!progress(done))
		{
			stopped = true;
			break;
		}
	}
	fclose(in);
	fclose(out);
	if (stopped)
	{
		remove(file.c_str());
		return -2;
	}
	return 200;
}

int lastError()
{
	return 0;
}
}
}
