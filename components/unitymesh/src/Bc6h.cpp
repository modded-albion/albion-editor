/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *
 * The block decoder below comes from bimg (src/image.cpp), with these changes: it decodes the unsigned format of
 * Unity, and it uses the standard library. bimg has this licence:
 *
 * Copyright 2010-2025 Branimir Karadzic
 *
 * Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
 * following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
 *    disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
 *    following disclaimer in the documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *****************************************************************************/

#include "Bc6h.h"

#include <cstring>

#include <algorithm>
#include <bit>
#include <cmath>

namespace moa::unitymesh
{

namespace
{
// clang-format off
static const uint16_t s_bptcP2[] =
{ //  3210     0000000000   1111111111   2222222222   3333333333
	0xcccc, // 0, 0, 1, 1,  0, 0, 1, 1,  0, 0, 1, 1,  0, 0, 1, 1
	0x8888, // 0, 0, 0, 1,  0, 0, 0, 1,  0, 0, 0, 1,  0, 0, 0, 1
	0xeeee, // 0, 1, 1, 1,  0, 1, 1, 1,  0, 1, 1, 1,  0, 1, 1, 1
	0xecc8, // 0, 0, 0, 1,  0, 0, 1, 1,  0, 0, 1, 1,  0, 1, 1, 1
	0xc880, // 0, 0, 0, 0,  0, 0, 0, 1,  0, 0, 0, 1,  0, 0, 1, 1
	0xfeec, // 0, 0, 1, 1,  0, 1, 1, 1,  0, 1, 1, 1,  1, 1, 1, 1
	0xfec8, // 0, 0, 0, 1,  0, 0, 1, 1,  0, 1, 1, 1,  1, 1, 1, 1
	0xec80, // 0, 0, 0, 0,  0, 0, 0, 1,  0, 0, 1, 1,  0, 1, 1, 1
	0xc800, // 0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 1,  0, 0, 1, 1
	0xffec, // 0, 0, 1, 1,  0, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1
	0xfe80, // 0, 0, 0, 0,  0, 0, 0, 1,  0, 1, 1, 1,  1, 1, 1, 1
	0xe800, // 0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 1,  0, 1, 1, 1
	0xffe8, // 0, 0, 0, 1,  0, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1
	0xff00, // 0, 0, 0, 0,  0, 0, 0, 0,  1, 1, 1, 1,  1, 1, 1, 1
	0xfff0, // 0, 0, 0, 0,  1, 1, 1, 1,  1, 1, 1, 1,  1, 1, 1, 1
	0xf000, // 0, 0, 0, 0,  0, 0, 0, 0,  0, 0, 0, 0,  1, 1, 1, 1
	0xf710, // 0, 0, 0, 0,  1, 0, 0, 0,  1, 1, 1, 0,  1, 1, 1, 1
	0x008e, // 0, 1, 1, 1,  0, 0, 0, 1,  0, 0, 0, 0,  0, 0, 0, 0
	0x7100, // 0, 0, 0, 0,  0, 0, 0, 0,  1, 0, 0, 0,  1, 1, 1, 0
	0x08ce, // 0, 1, 1, 1,  0, 0, 1, 1,  0, 0, 0, 1,  0, 0, 0, 0
	0x008c, // 0, 0, 1, 1,  0, 0, 0, 1,  0, 0, 0, 0,  0, 0, 0, 0
	0x7310, // 0, 0, 0, 0,  1, 0, 0, 0,  1, 1, 0, 0,  1, 1, 1, 0
	0x3100, // 0, 0, 0, 0,  0, 0, 0, 0,  1, 0, 0, 0,  1, 1, 0, 0
	0x8cce, // 0, 1, 1, 1,  0, 0, 1, 1,  0, 0, 1, 1,  0, 0, 0, 1
	0x088c, // 0, 0, 1, 1,  0, 0, 0, 1,  0, 0, 0, 1,  0, 0, 0, 0
	0x3110, // 0, 0, 0, 0,  1, 0, 0, 0,  1, 0, 0, 0,  1, 1, 0, 0
	0x6666, // 0, 1, 1, 0,  0, 1, 1, 0,  0, 1, 1, 0,  0, 1, 1, 0
	0x366c, // 0, 0, 1, 1,  0, 1, 1, 0,  0, 1, 1, 0,  1, 1, 0, 0
	0x17e8, // 0, 0, 0, 1,  0, 1, 1, 1,  1, 1, 1, 0,  1, 0, 0, 0
	0x0ff0, // 0, 0, 0, 0,  1, 1, 1, 1,  1, 1, 1, 1,  0, 0, 0, 0
	0x718e, // 0, 1, 1, 1,  0, 0, 0, 1,  1, 0, 0, 0,  1, 1, 1, 0
	0x399c, // 0, 0, 1, 1,  1, 0, 0, 1,  1, 0, 0, 1,  1, 1, 0, 0
	0xaaaa, // 0, 1, 0, 1,  0, 1, 0, 1,  0, 1, 0, 1,  0, 1, 0, 1
	0xf0f0, // 0, 0, 0, 0,  1, 1, 1, 1,  0, 0, 0, 0,  1, 1, 1, 1
	0x5a5a, // 0, 1, 0, 1,  1, 0, 1, 0,  0, 1, 0, 1,  1, 0, 1, 0
	0x33cc, // 0, 0, 1, 1,  0, 0, 1, 1,  1, 1, 0, 0,  1, 1, 0, 0
	0x3c3c, // 0, 0, 1, 1,  1, 1, 0, 0,  0, 0, 1, 1,  1, 1, 0, 0
	0x55aa, // 0, 1, 0, 1,  0, 1, 0, 1,  1, 0, 1, 0,  1, 0, 1, 0
	0x9696, // 0, 1, 1, 0,  1, 0, 0, 1,  0, 1, 1, 0,  1, 0, 0, 1
	0xa55a, // 0, 1, 0, 1,  1, 0, 1, 0,  1, 0, 1, 0,  0, 1, 0, 1
	0x73ce, // 0, 1, 1, 1,  0, 0, 1, 1,  1, 1, 0, 0,  1, 1, 1, 0
	0x13c8, // 0, 0, 0, 1,  0, 0, 1, 1,  1, 1, 0, 0,  1, 0, 0, 0
	0x324c, // 0, 0, 1, 1,  0, 0, 1, 0,  0, 1, 0, 0,  1, 1, 0, 0
	0x3bdc, // 0, 0, 1, 1,  1, 0, 1, 1,  1, 1, 0, 1,  1, 1, 0, 0
	0x6996, // 0, 1, 1, 0,  1, 0, 0, 1,  1, 0, 0, 1,  0, 1, 1, 0
	0xc33c, // 0, 0, 1, 1,  1, 1, 0, 0,  1, 1, 0, 0,  0, 0, 1, 1
	0x9966, // 0, 1, 1, 0,  0, 1, 1, 0,  1, 0, 0, 1,  1, 0, 0, 1
	0x0660, // 0, 0, 0, 0,  0, 1, 1, 0,  0, 1, 1, 0,  0, 0, 0, 0
	0x0272, // 0, 1, 0, 0,  1, 1, 1, 0,  0, 1, 0, 0,  0, 0, 0, 0
	0x04e4, // 0, 0, 1, 0,  0, 1, 1, 1,  0, 0, 1, 0,  0, 0, 0, 0
	0x4e40, // 0, 0, 0, 0,  0, 0, 1, 0,  0, 1, 1, 1,  0, 0, 1, 0
	0x2720, // 0, 0, 0, 0,  0, 1, 0, 0,  1, 1, 1, 0,  0, 1, 0, 0
	0xc936, // 0, 1, 1, 0,  1, 1, 0, 0,  1, 0, 0, 1,  0, 0, 1, 1
	0x936c, // 0, 0, 1, 1,  0, 1, 1, 0,  1, 1, 0, 0,  1, 0, 0, 1
	0x39c6, // 0, 1, 1, 0,  0, 0, 1, 1,  1, 0, 0, 1,  1, 1, 0, 0
	0x639c, // 0, 0, 1, 1,  1, 0, 0, 1,  1, 1, 0, 0,  0, 1, 1, 0
	0x9336, // 0, 1, 1, 0,  1, 1, 0, 0,  1, 1, 0, 0,  1, 0, 0, 1
	0x9cc6, // 0, 1, 1, 0,  0, 0, 1, 1,  0, 0, 1, 1,  1, 0, 0, 1
	0x817e, // 0, 1, 1, 1,  1, 1, 1, 0,  1, 0, 0, 0,  0, 0, 0, 1
	0xe718, // 0, 0, 0, 1,  1, 0, 0, 0,  1, 1, 1, 0,  0, 1, 1, 1
	0xccf0, // 0, 0, 0, 0,  1, 1, 1, 1,  0, 0, 1, 1,  0, 0, 1, 1
	0x0fcc, // 0, 0, 1, 1,  0, 0, 1, 1,  1, 1, 1, 1,  0, 0, 0, 0
	0x7744, // 0, 0, 1, 0,  0, 0, 1, 0,  1, 1, 1, 0,  1, 1, 1, 0
	0xee22, // 0, 1, 0, 0,  0, 1, 0, 0,  0, 1, 1, 1,  0, 1, 1, 1
};

static const uint8_t s_bptcA2[] =
{
	15, 15, 15, 15, 15, 15, 15, 15,
	15, 15, 15, 15, 15, 15, 15, 15,
	15,  2,  8,  2,  2,  8,  8, 15,
	 2,  8,  2,  2,  8,  8,  2,  2,
	15, 15,  6,  8,  2,  8, 15, 15,
	 2,  8,  2,  2,  2, 15, 15,  6,
	 6,  2,  6,  8, 15, 15,  2,  2,
	15, 15, 15, 15, 15,  2,  2, 15,
};

static const uint8_t s_bptcFactors[3][16] =
{
	{  0, 21, 43, 64,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 },
	{  0,  9, 18, 27, 37, 46, 55, 64,  0,  0,  0,  0,  0,  0,  0,  0 },
	{  0,  4,  9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 },
};

struct BitReader
{
	BitReader(const uint8_t* _data, uint16_t _bitPos = 0)
		: m_data(_data)
		, m_bitPos(_bitPos)
	{
	}

	uint16_t read(uint8_t _numBits)
	{
		const uint16_t pos   = m_bitPos / 8;
		const uint16_t shift = m_bitPos & 7;
		uint32_t data = 0;
		std::memcpy(&data, &m_data[pos], std::min(4, 16-pos) );
		m_bitPos += _numBits;
		return uint16_t( (data >> shift) & ( (1 << _numBits)-1) );
	}

	uint16_t peek(uint16_t _offset, uint8_t _numBits)
	{
		const uint16_t bitPos = m_bitPos + _offset;
		const uint16_t shift  = bitPos & 7;
		uint16_t pos  = bitPos / 8;
		uint32_t data = 0;
		std::memcpy(&data, &m_data[pos], std::min(4, 16-pos) );
		return uint8_t( (data >> shift) & ( (1 << _numBits)-1) );
	}

	const uint8_t* m_data;
	uint16_t m_bitPos;
};

static uint16_t bc6hUnquantize(uint16_t _value, bool _signed, uint8_t _endpointBits)
{
	const uint16_t maxValue = 1<<(_endpointBits-1);

	if (_signed)
	{
		if (_endpointBits >= 16)
		{
			return _value;
		}

		const bool sign = !!(_value & 0x8000);
		_value &= 0x7fff;

		uint16_t unq;

		if (0 == _value)
		{
			unq = 0;
		}
		else if (_value >= maxValue-1)
		{
			unq = 0x7fff;
		}
		else
		{
			unq = ( (_value<<15) + 0x4000) >> (_endpointBits-1);
		}

		return sign ? -unq : unq;
	}

	if (_endpointBits >= 15)
	{
		return _value;
	}

	if (0 == _value)
	{
		return 0;
	}

	if (_value == maxValue)
	{
		return UINT16_MAX;
	}

	return ( (_value<<15) + 0x4000) >> (_endpointBits-1);
}

static uint16_t bc6hUnquantizeFinal(uint16_t _value, bool _signed)
{
	if (_signed)
	{
		const uint16_t sign = _value & 0x8000;
		_value &= 0x7fff;

		return ( (_value * 31) >> 5) | sign;
	}

	return (_value * 31) >> 6;
}

static uint16_t signExtend(uint16_t _value, uint8_t _numBits)
{
	const uint16_t mask   = 1 << (_numBits - 1);
	const uint16_t result = (_value ^ mask) - mask;

	return result;
}

struct Bc6hModeInfo
{
	uint8_t transformed;
	uint8_t partitionBits;
	uint8_t endpointBits;
	uint8_t deltaBits[3];
};

static const Bc6hModeInfo s_bc6hModeInfo[] =
{ //  +--------------------------- transformed
  //  |  +------------------------ partition bits
  //  |  |  +--------------------- endpoint bits
  //  |  |  |      +-------------- delta bits
	{ 1, 5, 10, {  5,  5,  5 } }, // 00    2-bits
	{ 1, 5,  7, {  6,  6,  6 } }, // 01
	{ 1, 5, 11, {  5,  4,  4 } }, // 00010 5-bits
	{ 0, 0, 10, { 10, 10, 10 } }, // 00011
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5, 11, {  4,  5,  4 } }, // 00110
	{ 1, 0, 11, {  9,  9,  9 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5, 11, {  4,  4,  5 } }, // 00010
	{ 1, 0, 12, {  8,  8,  8 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5,  9, {  5,  5,  5 } }, // 00010
	{ 1, 0, 16, {  4,  4,  4 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5,  8, {  6,  5,  5 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5,  8, {  5,  6,  5 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 1, 5,  8, {  5,  5,  6 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 0,  0, {  0,  0,  0 } }, // -
	{ 0, 5,  6, {  6,  6,  6 } }, // 00010
	{ 0, 0,  0, {  0,  0,  0 } }, // -
};

static void decodeBlockBc6h(uint16_t _dst[16*3], const uint8_t _src[16], bool _signed)
{
	uint8_t src[16];
	std::memcpy(src, _src, 16);

	BitReader bit(src);

	uint8_t mode = uint8_t(bit.read(2));

	uint16_t epR[4] = { /* rw, rx, ry, rz */ };
	uint16_t epG[4] = { /* gw, gx, gy, gz */ };
	uint16_t epB[4] = { /* bw, bx, by, bz */ };

	if (mode & 2)
	{
		// 5-bit mode
		mode |= bit.read(3) << 2;

		if (0 == s_bc6hModeInfo[mode].endpointBits)
		{
			std::memset(_dst, 0, 16*3*2);
			return;
		}

		switch (mode)
		{
		case 2:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 5) <<  0;
			epR[0] |= bit.read( 1) << 10;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 4) <<  0;
			epG[0] |= bit.read( 1) << 10;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 4) <<  0;
			epB[0] |= bit.read( 1) << 10;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 3:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read(10) <<  0;
			epG[1] |= bit.read(10) <<  0;
			epB[1] |= bit.read(10) <<  0;
			break;

		case 6:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 4) <<  0;
			epR[0] |= bit.read( 1) << 10;
			epG[3] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 5) <<  0;
			epG[0] |= bit.read( 1) << 10;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 4) <<  0;
			epB[0] |= bit.read( 1) << 10;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 4) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 4) <<  0;
			epG[2] |= bit.read( 1) <<  4;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 7:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 9) <<  0;
			epR[0] |= bit.read( 1) << 10;
			epG[1] |= bit.read( 9) <<  0;
			epG[0] |= bit.read( 1) << 10;
			epB[1] |= bit.read( 9) <<  0;
			epB[0] |= bit.read( 1) << 10;
			break;

		case 10:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 4) <<  0;
			epR[0] |= bit.read( 1) << 10;
			epB[2] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 4) <<  0;
			epG[0] |= bit.read( 1) << 10;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 5) <<  0;
			epB[0] |= bit.read( 1) << 10;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 4) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 4) <<  0;
			epB[3] |= bit.read( 1) <<  4;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 11:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 8) <<  0;
			epR[0] |= bit.read( 1) << 11;
			epR[0] |= bit.read( 1) << 10;
			epG[1] |= bit.read( 8) <<  0;
			epG[0] |= bit.read( 1) << 11;
			epG[0] |= bit.read( 1) << 10;
			epB[1] |= bit.read( 8) <<  0;
			epB[0] |= bit.read( 1) << 11;
			epB[0] |= bit.read( 1) << 10;
			break;

		case 14:
			epR[0] |= bit.read( 9) <<  0;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 9) <<  0;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 9) <<  0;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 5) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 15:
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 4) <<  0;
			epR[0] |= bit.read( 1) << 15;
			epR[0] |= bit.read( 1) << 14;
			epR[0] |= bit.read( 1) << 13;
			epR[0] |= bit.read( 1) << 12;
			epR[0] |= bit.read( 1) << 11;
			epR[0] |= bit.read( 1) << 10;
			epG[1] |= bit.read( 4) <<  0;
			epG[0] |= bit.read( 1) << 15;
			epG[0] |= bit.read( 1) << 14;
			epG[0] |= bit.read( 1) << 13;
			epG[0] |= bit.read( 1) << 12;
			epG[0] |= bit.read( 1) << 11;
			epG[0] |= bit.read( 1) << 10;
			epB[1] |= bit.read( 4) <<  0;
			epB[0] |= bit.read( 1) << 15;
			epB[0] |= bit.read( 1) << 14;
			epB[0] |= bit.read( 1) << 13;
			epB[0] |= bit.read( 1) << 12;
			epB[0] |= bit.read( 1) << 11;
			epB[0] |= bit.read( 1) << 10;
			break;

		case 18:
			epR[0] |= bit.read( 8) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 8) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 8) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 6) <<  0;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 6) <<  0;
			epR[3] |= bit.read( 6) <<  0;
			break;

		case 22:
			epR[0] |= bit.read( 8) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 8) <<  0;
			epG[2] |= bit.read( 1) <<  5;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 8) <<  0;
			epG[3] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 5) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 6) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 26:
			epR[0] |= bit.read( 8) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 8) <<  0;
			epB[2] |= bit.read( 1) <<  5;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 8) <<  0;
			epB[3] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 5) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 6) <<  0;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 30:
			epR[0] |= bit.read( 6) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epB[3] |= bit.read( 1) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 6) <<  0;
			epG[2] |= bit.read( 1) <<  5;
			epB[2] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  2;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 6) <<  0;
			epG[3] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  3;
			epB[3] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 6) <<  0;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 6) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 6) <<  0;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 6) <<  0;
			epR[3] |= bit.read( 6) <<  0;
			break;

		default:
			break;
		}
	}
	else
	{
		switch (mode)
		{
		case 0:
			epG[2] |= bit.read( 1) <<  4;
			epB[2] |= bit.read( 1) <<  4;
			epB[3] |= bit.read( 1) <<  4;
			epR[0] |= bit.read(10) <<  0;
			epG[0] |= bit.read(10) <<  0;
			epB[0] |= bit.read(10) <<  0;
			epR[1] |= bit.read( 5) <<  0;
			epG[3] |= bit.read( 1) <<  4;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  2;
			epR[3] |= bit.read( 5) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			break;

		case 1:
			epG[2] |= bit.read( 1) <<  5;
			epG[3] |= bit.read( 1) <<  4;
			epG[3] |= bit.read( 1) <<  5;
			epR[0] |= bit.read( 7) <<  0;
			epB[3] |= bit.read( 1) <<  0;
			epB[3] |= bit.read( 1) <<  1;
			epB[2] |= bit.read( 1) <<  4;
			epG[0] |= bit.read( 7) <<  0;
			epB[2] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  2;
			epG[2] |= bit.read( 1) <<  4;
			epB[0] |= bit.read( 7) <<  0;
			epB[3] |= bit.read( 1) <<  3;
			epB[3] |= bit.read( 1) <<  5;
			epB[3] |= bit.read( 1) <<  4;
			epR[1] |= bit.read( 6) <<  0;
			epG[2] |= bit.read( 4) <<  0;
			epG[1] |= bit.read( 6) <<  0;
			epG[3] |= bit.read( 4) <<  0;
			epB[1] |= bit.read( 6) <<  0;
			epB[2] |= bit.read( 4) <<  0;
			epR[2] |= bit.read( 6) <<  0;
			epR[3] |= bit.read( 6) <<  0;
			break;

		default:
			break;
		}
	}

	const Bc6hModeInfo mi = s_bc6hModeInfo[mode];

	if (_signed)
	{
		epR[0] = signExtend(epR[0], mi.endpointBits);
		epG[0] = signExtend(epG[0], mi.endpointBits);
		epB[0] = signExtend(epB[0], mi.endpointBits);
	}

	const uint8_t numSubsets = !!mi.partitionBits + 1;

	for (uint8_t ii = 1, num = numSubsets*2; ii < num; ++ii)
	{
		if (_signed
		||  mi.transformed)
		{
			epR[ii] = signExtend(epR[ii], mi.deltaBits[0]);
			epG[ii] = signExtend(epG[ii], mi.deltaBits[1]);
			epB[ii] = signExtend(epB[ii], mi.deltaBits[2]);
		}

		if (mi.transformed)
		{
			const uint16_t mask = (1<<mi.endpointBits) - 1;

			epR[ii] = (epR[ii] + epR[0]) & mask;
			epG[ii] = (epG[ii] + epG[0]) & mask;
			epB[ii] = (epB[ii] + epB[0]) & mask;

			if (_signed)
			{
				epR[ii] = signExtend(epR[ii], mi.endpointBits);
				epG[ii] = signExtend(epG[ii], mi.endpointBits);
				epB[ii] = signExtend(epB[ii], mi.endpointBits);
			}
		}
	}

	for (uint8_t ii = 0, num = numSubsets*2; ii < num; ++ii)
	{
		epR[ii] = bc6hUnquantize(epR[ii], _signed, mi.endpointBits);
		epG[ii] = bc6hUnquantize(epG[ii], _signed, mi.endpointBits);
		epB[ii] = bc6hUnquantize(epB[ii], _signed, mi.endpointBits);
	}

	const uint8_t partitionSetIdx = uint8_t(mi.partitionBits ? bit.read(5) : 0);
	const uint8_t indexBits = mi.partitionBits ? 3 : 4;
	const uint8_t* factors  = s_bptcFactors[indexBits-2];

	for (uint8_t yy = 0; yy < 4; ++yy)
	{
		for (uint8_t xx = 0; xx < 4; ++xx)
		{
			const uint8_t idx = yy*4+xx;

			uint8_t subsetIndex = 0;
			uint8_t indexAnchor = 0;

			if (0 != mi.partitionBits)
			{
				subsetIndex = (s_bptcP2[partitionSetIdx] >> idx) & 1;
				indexAnchor = subsetIndex ? s_bptcA2[partitionSetIdx] : 0;
			}

			const uint8_t anchor = idx == indexAnchor;
			const uint8_t num    = indexBits - anchor;
			const uint8_t index  = (uint8_t)bit.read(num);

			const uint8_t fc  = factors[index];
			const uint8_t fca = 64 - fc;
			const uint8_t fcb = fc;

			subsetIndex *= 2;
			uint16_t rr = bc6hUnquantizeFinal( (epR[subsetIndex]*fca + epR[subsetIndex + 1]*fcb + 32) >> 6, _signed);
			uint16_t gg = bc6hUnquantizeFinal( (epG[subsetIndex]*fca + epG[subsetIndex + 1]*fcb + 32) >> 6, _signed);
			uint16_t bb = bc6hUnquantizeFinal( (epB[subsetIndex]*fca + epB[subsetIndex + 1]*fcb + 32) >> 6, _signed);

			uint16_t* rgba = &_dst[idx*3];
			rgba[0] = rr;
			rgba[1] = gg;
			rgba[2] = bb;
		}
	}
}
// clang-format on

/// Change a half float (IEEE 754 binary16) to a float.
[[nodiscard]] float HalfToFloat(uint16_t half)
{
	const uint32_t sign = (half & 0x8000u) << 16;
	const uint32_t exponent = (half >> 10) & 0x1fu;
	const uint32_t mantissa = half & 0x3ffu;
	if (exponent == 0)
	{
		const float value = std::ldexp(static_cast<float>(mantissa), -24);
		return sign != 0 ? -value : value;
	}
	if (exponent == 31)
	{
		return std::bit_cast<float>(sign | 0x7f800000u | (mantissa << 13));
	}
	return std::bit_cast<float>(sign | ((exponent + 112) << 23) | (mantissa << 13));
}
} // namespace

std::vector<float> DecodeBc6hUnsigned(uint32_t width, uint32_t height, std::span<const std::byte> bytes)
{
	std::vector<float> pixels(static_cast<size_t>(width) * height * 4, 0.0f);
	const uint32_t blocksX = (width + 3) / 4;
	const uint32_t blocksY = (height + 3) / 4;
	if (bytes.size() < static_cast<size_t>(blocksX) * blocksY * 16)
	{
		return pixels;
	}
	uint16_t block[16 * 3];
	for (uint32_t by = 0; by < blocksY; ++by)
	{
		for (uint32_t bx = 0; bx < blocksX; ++bx)
		{
			const auto* source = reinterpret_cast<const uint8_t*>(bytes.data()) + (static_cast<size_t>(by) * blocksX + bx) * 16;
			decodeBlockBc6h(block, source, false);
			for (uint32_t y = 0; y < 4; ++y)
			{
				for (uint32_t x = 0; x < 4; ++x)
				{
					const uint32_t px = bx * 4 + x;
					const uint32_t py = by * 4 + y;
					if (px >= width || py >= height)
					{
						continue;
					}
					float* target = pixels.data() + (static_cast<size_t>(py) * width + px) * 4;
					const uint16_t* texel = block + (y * 4 + x) * 3;
					target[0] = HalfToFloat(texel[0]);
					target[1] = HalfToFloat(texel[1]);
					target[2] = HalfToFloat(texel[2]);
					target[3] = 1.0f;
				}
			}
		}
	}
	return pixels;
}

} // namespace moa::unitymesh
