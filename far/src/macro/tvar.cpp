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
	swprintf(str, ARRAYSIZE(str)-1, L"%.14g", num);
	return str;
}

TVar::TVar(int64_t v) :
	vType(vtInteger),
	inum(v)
{
}

TVar::TVar(int v) :
	vType(vtInteger),
	inum((int64_t)v)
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

TVar::TVar(const TVar& v) :
	vType(v.vType),
	inum(v.inum),
	str(v.str)
{
}

int64_t TVar::i() const
{
	return isInteger() ? inum : isDouble() ? (int64_t)dnum : _wtoi64(str.c_str());
}

double TVar::d() const
{
	wchar_t *endptr;
	return isDouble() ? dnum : isInteger() ? (double)inum : wcstod(str.c_str(), &endptr);
}

const wchar_t *TVar::s() const
{
	if (isUnknown())
		return L"";

	if (isString())
		return str.c_str();

	return isInteger()? (::toString(inum)) : (::toString(dnum));
}

const wchar_t *TVar::toString()
{
	wchar_t s[256] = {0};

	switch (vType)
	{
		case vtDouble:
			far_wcsncpy(s, ::toString(dnum),ARRAYSIZE(s));
			break;
		case vtInteger:
		case vtTable:
			far_wcsncpy(s, ::toString(inum),ARRAYSIZE(s));
			break;
		case vtString:
			return str.c_str();
		case vtUnknown:
			break;
	}

	str = s;
	vType = vtString;
	return str.c_str();
}

int64_t TVar::toInteger()
{
	if (vType == vtString)
		inum = _wtoi64(str.c_str());
	else if (vType == vtDouble)
		inum=(int64_t)dnum;

	vType = vtInteger;
	return inum;
}

double TVar::toDouble()
{
	if (vType == vtString)
	{
		wchar_t *endptr;
		dnum = wcstod(str.c_str(), &endptr);
	}
	else if (vType == vtInteger)
		dnum=(double)inum;

	vType = vtDouble;
	return dnum;
}

int64_t TVar::getInteger() const
{
	if (vType == vtString)
		return _wtoi64(str.c_str());
	else if (vType == vtDouble)
		return static_cast<int64_t>(dnum);
	else
		return inum;
}

int32_t TVar::getInt32() const
{
	return static_cast<int32_t>(getInteger());
}

double TVar::getDouble() const
{
	double ret = dnum;

	if (vType == vtString)
	{
		wchar_t *endptr;
		ret = wcstod(str.c_str(), &endptr);
	}
	else if (vType == vtInteger)
		ret = (double)inum;

	return ret;
};

int64_t TVar::asInteger() const
{
	switch (vType)
	{
	case vtInteger:
	case vtTable:
	case vtUnknown:
		return inum;

	case vtDouble:
		return dnum;

	case vtString:
		{
			long long val;
			return 1 == swscanf(str.c_str(), L"%lld", &val) ? val : 0;
		}

	default:
		return 0;
	}
}

double TVar::asDouble() const
{
	switch (vType)
	{
	case vtInteger:
	case vtTable:
	case vtUnknown:
		return inum;

	case vtDouble:
		return dnum;

	case vtString:
		{
			double val;
			return 1 == swscanf(str.c_str(), L"%lf", &val) ? val : 0;
		}

	default:
		return 0;
	}
}

bool TVar::isNumericZero() const
{
	switch (vType)
	{
	case vtInteger:
	case vtDouble:
		return dnum == 0.0;

	default:
		return false;
	}
}
