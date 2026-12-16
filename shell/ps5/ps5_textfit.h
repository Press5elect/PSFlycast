/*
	PSFlyCast: a text cut to a width with "..." after it, the text walked through once.

	The interface cut its texts (list rows, settings rows, cards) by measuring the whole text
	again after each character taken off its end: quadratic, with an allocation each time, for
	every row of every frame. ImGui's width of a line is its characters' advances added up from
	the left (ImFontCalcTextSizeEx), so the width of every beginning of the text is known after one
	pass, and the three dots are three more additions: the same widths, added in the same order,
	so the same cut. (After Crux2's fit(), a4ebf88: 0 of 351 pictures changed on its bench.)
*/
#pragma once

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <string>

namespace ps5::textfit
{

// How many bytes of the text's beginning fit `width` (in units; ImGui's pixels are units * scale)
// with "..." after them; -1 for a text this cannot walk through once (a line break in it, bytes
// that are no character, or a long one): the caller measures it as before.
inline long fittingBytes(ImFont *font, float px, float scale, const std::string& s, float width)
{
	constexpr size_t Most = 384;
	if (s.size() >= Most || s.find_first_of(std::string("\n\r\0", 3)) != std::string::npos)
		return -1;
	float upTo[Most + 1];		// the width of the text's first n bytes, in pixels; < 0 inside a character
	upTo[0] = 0;
	const char *const begin = s.c_str();
	const char *const end = begin + s.size();
	float line = 0;
	for (const char *at = begin; at < end;)
	{
		unsigned int c = (unsigned char)*at;
		const int bytes = c < 0x80 ? 1 : ImTextCharFromUtf8(&c, at, end);
		if (c == IM_UNICODE_CODEPOINT_INVALID || bytes < 1)
			return -1;
		const char *const next = std::min(end, at + bytes);
		line += font->CalcTextSizeA(px, FLT_MAX, 0.f, at, next).x;
		for (const char *inside = at + 1; inside < next; inside++)
			upTo[inside - begin] = -1;
		upTo[next - begin] = line;
		at = next;
	}
	const float dot = font->CalcTextSizeA(px, FLT_MAX, 0.f, ".").x;
	const auto byte = [&s](size_t i) { return (unsigned char)s[i]; };
	size_t length = s.size();
	while (length > 0)
	{
		if (upTo[length] < 0)
			return -1;		// not at a character's start (cannot happen for text that was read whole)
		float w = upTo[length];
		for (int i = 0; i < 3; i++)
			w += dot;
		if (w / scale <= width)
			break;
		// One character off the end, all its bytes.
		length--;
		while (length > 0 && (byte(length) & 0xc0) == 0x80)
			length--;
	}
	return (long)length;
}

} // namespace ps5::textfit
