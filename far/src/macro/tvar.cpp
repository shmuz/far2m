/*
tvar.cpp

Реализация класса TVar (для макросов)

*/
/*
Copyright (c) 1996 Eugene Roshal
Copyright (c) 2000 Far Group
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the authors may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

//---------------------------------------------------------------
// If this code works, it was written by Alexander Nazarenko.
// If not, I don't know who wrote it.
//---------------------------------------------------------------

#include "headers.hpp"

#include "tvar.hpp"

static const wchar_t *toString(int64_t num)
{
	static wchar_t str[128];
	_i64tow(num, str, 10);
	return str;
}

static const wchar_t *toString(double num)
{
	static wchar_t str[256];
	swprintf(str, ARRAYSIZE(str), L"%.14g", num);
	return str;
}

TVar::TVar(int64_t v) :
	vType(vtInteger),
	inum(v)
{
}

TVar::TVar(int v) :
	vType(vtInteger),
	inum(v)
{
}

TVar::TVar(double v) :
	vType(vtDouble),
	dnum(v)
{
}

TVar::TVar(const wchar_t *v) :
	vType(vtString),
	inum(0),
	str(v ? v : L"")
{
}

const wchar_t *TVar::s() const
{
	switch (vType)
	{
		case vtString:
			return str.c_str();
		case vtInteger:
			return ::toString(inum);
		case vtDouble:
			return ::toString(dnum);
		default:
			return L"";
	}
}

const wchar_t *TVar::toString()
{
	switch (vType)
	{
		case vtDouble:
			str = ::toString(dnum);
			break;
		case vtInteger:
			str = ::toString(inum);
			break;
		case vtString:
			return str.c_str();
		case vtUnknown:
			str.clear();
			break;
	}

	vType = vtString;
	return str.c_str();
}

int64_t TVar::toInteger()
{
	switch (vType)
	{
		case vtInteger:
			return inum;
		case vtDouble:
			inum = static_cast<int64_t>(dnum);
			break;
		case vtString:
			inum = _wtoi64(str.c_str());
			break;
		case vtUnknown:
			inum = 0;
			break;
	}

	vType = vtInteger;
	return inum;
}

double TVar::toDouble()
{
	switch (vType)
	{
		case vtDouble:
			return dnum;
		case vtInteger:
			dnum = static_cast<double>(inum);
			break;
		case vtString:
			dnum = wcstod(str.c_str(), nullptr);
			break;
		case vtUnknown:
			dnum = 0.0;
			break;
	}

	vType = vtDouble;
	return dnum;
}

int64_t TVar::asInteger() const
{
	switch (vType)
	{
		case vtInteger:
			return inum;
		case vtDouble:
			return static_cast<int64_t>(dnum);
		case vtString:
			return _wtoi64(str.c_str());
		default:
			return 0;
	}
}

double TVar::asDouble() const
{
	switch (vType)
	{
		case vtDouble:
			return dnum;
		case vtInteger:
			return static_cast<double>(inum);
		case vtString:
			return wcstod(str.c_str(), nullptr);
		default:
			return 0.0;
	}
}

bool TVar::isNumericZero() const
{
	switch (vType)
	{
		case vtInteger:
			return inum == 0;
		case vtDouble:
			return dnum == 0.0;
		default:
			return false;
	}
}
