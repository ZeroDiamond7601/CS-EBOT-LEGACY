//
// Custom Lib For E-Bot
// E-Bot is ai controlled players for counter-strike 1.6
// 
// For reduce glibc requirements and take full advantage of compiler optimizations
// And to get same results/performance on every OS
//

#include <core.h>
#include <rng.h>

#define USE_SSE2
#include <sse_mathfun.h>
#include <sse_mathfun_extension.h>

#ifndef PLATFORM_WIN32
#include <limits.h>
#ifndef UINT64_MAX
#define UINT64_MAX (__UINT64_MAX__)
#endif
#ifndef SIZE_MAX
#define SIZE_MAX (~(size_t)0)
#endif
#endif

int CRandomInt(const int min, const int max)
{
	const int64_t low = min < max ? min : max;
	const int64_t high = min < max ? max : min;
	const uint64_t span = static_cast<uint64_t>(high - low) + 1;
	const uint64_t draw = span <= 32768 ? static_cast<uint64_t>(frand()) : fnext();
	return static_cast<int>(low + static_cast<int64_t>(draw % span));
}

float CRandomFloat(const float min, const float max)
{
	const double low = min < max ? min : max;
	const double high = min < max ? max : min;
	const double fraction = static_cast<double>(fnext() >> 11) / 9007199254740992.0;
	return static_cast<float>(low + fraction * (high - low));
}

bool ChanceOf(const int number)
{
	return CRandomInt(1, 100) <= number;
}

float SquaredF(const float value)
{
	return value * value;
}

float SquaredI(const int value)
{
	return static_cast<float>(static_cast<int64_t>(value) * value);
}

int Squared(const int value)
{
	const int64_t squared = static_cast<int64_t>(value) * value;
	return squared > INT_MAX ? INT_MAX : static_cast<int>(squared);
}

float AddTime(const float time)
{
	return engine->GetTime() + time;
}

float cclampf(const float a, const float b, const float c)
{
	if (a > c)
		return c;

	if (a < b)
		return b;

	return a;
}

int cclamp(const int a, const int b, const int c)
{
	if (a > c)
		return c;

	if (a < b)
		return b;

	return a;
}

float cmaxf(const float a, const float b)
{
	if (a > b)
		return a;

	return b;
}

float cminf(const float a, const float b)
{
	if (a < b)
		return a;

	return b;
}

int cmax(const int a, const int b)
{
	if (a > b)
		return a;

	return b;
}

int cmin(const int a, const int b)
{
	if (a < b)
		return a;

	return b;
}

float csqrtf(const float value)
{
	return _mm_cvtss_f32(_mm_sqrt_ss(_mm_load_ss(&value)));
}

float crsqrtf(const float value)
{
	return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_load_ss(&value)));
}

float ccosf(const float value)
{
	return _mm_cvtss_f32(cos_ps(_mm_load_ss(&value)));
}

float csinf(const float value)
{
	return _mm_cvtss_f32(sin_ps(_mm_load_ss(&value)));
}

void csincosf(const float radians, float& sine, float& cosine)
{
	__m128 sse_s, sse_c;
	__m128* s = &sse_s;
	__m128* c = &sse_c;
	sincos_ps(_mm_load_ss(&radians), s, c);
	sine = _mm_cvtss_f32(*s);
	cosine = _mm_cvtss_f32(*c);
}

float catan2f(const float x, const float y)
{
	return _mm_cvtss_f32(atan2_ps(_mm_load_ss(&x), _mm_load_ss(&y)));
}

float ctanf(const float value)
{
	return _mm_cvtss_f32(tan_ps(_mm_load_ss(&value)));
}

// http://wurstcaptures.untergrund.net/assembler_tricks.html
float cpowf(const float a, const float b)
{
	return (a / (b - a * b + a));
}

float cabsf(const float value)
{
	if (value < 0.0f)
		return -value;

	return value;
}

int cabs(const int value)
{
	if (value == INT_MIN)
		return INT_MAX;
	if (value < 0)
		return -value;

	return value;
}

float cceilf(const float value)
{
	return value < 0.0f ? floorf(value) : ceilf(value);
}

double cceil(const double value)
{
	return value < 0.0 ? floor(value) : ceil(value);
}

float cfloorf(const float value)
{
	return truncf(value);
}

double cfloor(const double value)
{
	return trunc(value);
}

float croundf(const float value)
{
	float result = truncf(value);

	if (value < 0.0f)
	{
		if (result - 0.5f > value)
			result -= 1.0f;
	}
	else
	{
		if (result + 0.5f < value)
			result += 1.0f;
	}

	return result;
}

double cround(const double value)
{
	double result = trunc(value);

	if (value < 0.0)
	{
		if (result - 0.5 > value)
			result -= 1.0;
	}
	else
	{
		if (result + 0.5 < value)
			result += 1.0;
	}

	return result;
}

size_t cstrlen(const char* str)
{
	if (str == nullptr)
		return 0;

	size_t cache = 0;
	while (cache < SIZE_MAX && str[cache] != '\0')
		cache++;

	return cache;
}

// this fixes bot spectator bug in linux builds
// glibc's strcmp is not working like windows's strcmp, so it retuns incorrect value that causing bot always be in spectating team...
int cstrcmp(const char* str1, const char* str2)
{
	if (str1 == nullptr)
		return -1;

	if (str2 == nullptr)
		return -1;

	int t1, t2;

	do
	{
		t1 = *str1; t2 = *str2;
		if (t1 != t2)
		{
			if (t1 > t2)
				return 1;

			return -1;
		}

		if (!t1)
			return 0;

		str1++;
		str2++;

	} while (true);

	return -1;
}

int cstrncmp(const char* str1, const char* str2, const size_t num)
{
	if (str1 == nullptr)
		return 0;

	if (str2 == nullptr)
		return 0;

	for (size_t cache = 0; cache < num; ++cache)
	{
		if (str1[cache] != str2[cache])
			return (str1[cache] < str2[cache]) ? -1 : 1;
		else if (str1[cache] == '\0')
			return 0;
	}

	return 0;
}

void cstrcpy(char* dest, const char* src)
{
	while (*src != '\0')
	{
		*dest = *src;
		dest++;
		src++;
	}

	*dest = '\0';
}

void cmemcpy(void* dest, const void* src, const size_t size)
{
	char* dest2 = static_cast<char*>(dest);
	const char* src2 = static_cast<const char*>(src);

	for (size_t cache = 0; cache < size; cache++)
		dest2[cache] = src2[cache];
}

void cmemset(void* dest, const int value, const size_t count)
{
	unsigned char* ptr = static_cast<unsigned char*>(dest);
	const unsigned char byteValue = static_cast<unsigned char>(value);

	for (size_t cache = 0; cache < count; cache++)
	{
		*ptr = byteValue;
		ptr++;
	}
}

void* cmemmove(void* dest, const void* src, size_t count)
{
	unsigned char* d = static_cast<unsigned char*>(dest);
	const unsigned char* s = static_cast<const unsigned char*>(src);

	if (d == s)
		return dest;

	if (d < s)
	{
		while (count--)
			*d++ = *s++;
	}
	else
	{
		d += count;
		s += count;
		while (count--)
			*--d = *--s;
	}

	return dest;
}

int cctz(unsigned int value)
{
	if (value == 0)
		return sizeof(unsigned int) * 8;

	size_t cache = 0;
	while ((value & 1) == 0)
	{
		value >>= 1;
		cache++;
	}

	return cache;
}

int ctolower(const int value)
{
	if (value >= 'A' && value <= 'Z')
		return value + ('a' - 'A');

	return value;
}

int ctoupper(const int value)
{
	if (value >= 'a' && value <= 'z')
		return value - 'a' + 'A';

	return value;
}

int cstricmp(const char* str1, const char* str2)
{
	while (*str1 && *str2)
	{
		const int result = ctolower(*str1) - ctolower(*str2);
		if (result != 0)
			return result;

		str1++;
		str2++;
	}

	return ctolower(*str1) - ctolower(*str2);
}

bool cspace(const int str)
{
	return (str == L' ' || str == L'\t' || str == L'\n' || str == L'\r' || str == L'\f' || str == L'\v');
}

void cstrtrim(char* string)
{
	if (string == nullptr)
		return;

	const char* start = string;
	while (cspace(*start))
		++start;
	const char* end = start + cstrlen(start);
	while (end > start && cspace(end[-1]))
		--end;

	const size_t length = end - start;
	cmemmove(string, start, length);
	string[length] = 0;
}

char* cstrstr(char* str1, const char* str2)
{
	if (*str2 == '\0')
		return str1;

	while (*str1 != '\0')
	{
		const char* p1 = str1;
		const char* p2 = str2;

		while (*p1 != '\0' && *p2 != '\0' && *p1 == *p2)
		{
			p1++;
			p2++;
		}

		if (*p2 == '\0')
			return str1;

		str1++;
	}

	return nullptr;
}

char* cstrncpy(char* dest, const char* src, const size_t count)
{
	char* destPtr = dest;
	const char* srcPtr = src;

	size_t cache = 0;
	for (; cache < count && *srcPtr != '\0'; cache++, destPtr++, srcPtr++)
		*destPtr = *srcPtr;

	for (; cache < count; cache++, destPtr++)
		*destPtr = '\0';

	return dest;
}

char* cstrcat(char* dest, const char* src)
{
	while (*dest != '\0')
		dest++;

	while (*src != '\0')
	{
		*dest = *src;
		dest++;
		src++;
	}

	*dest = '\0';
	return dest;
}

int cstrcoll(const char* str1, const char* str2)
{
	if (str1 == nullptr || str2 == nullptr)
		return 0;

	while (*str1 != '\0' && *str2 != '\0')
	{
		if (*str1 < *str2)
			return -1;
		else if (*str1 > *str2)
			return 1;

		str1++;
		str2++;
	}

	if (*str1 == '\0' && *str2 != '\0')
		return -1;
	else if (*str1 != '\0' && *str2 == '\0')
		return 1;

	return 0;
}

size_t cstrspn(const char* str, const char* charset)
{
	if (str == nullptr || charset == nullptr)
		return 0;

	size_t cache = 0;
	while (*str != '\0')
	{
		const char* charset_ptr = charset;
		bool found = false;

		while (*charset_ptr != '\0')
		{
			if (*charset_ptr == *str)
			{
				found = true;
				break;
			}

			charset_ptr++;
		}

		if (!found)
			break;

		cache++;
		str++;
	}

	return cache;
}

size_t cstrcspn(const char* str, const char* charset)
{
	if (str == nullptr || charset == nullptr)
		return 0;

	size_t cache = 0;
	while (*str != '\0')
	{
		const char* charset_ptr = charset;
		bool found = false;

		while (*charset_ptr != '\0')
		{
			if (*charset_ptr == *str)
			{
				found = true;
				break;
			}

			charset_ptr++;
		}

		if (found)
			break;

		cache++;
		str++;
	}

	return cache;
}

int catoi(const char* str)
{
	if (str == nullptr)
		return -1;

	while (*str == ' ')
		++str;
	const bool negative = *str == '-';
	if (*str == '-' || *str == '+')
		++str;

	const unsigned int limit = static_cast<unsigned int>(INT_MAX) + (negative ? 1u : 0u);
	unsigned int result = 0;
	for (; *str >= '0' && *str <= '9'; ++str)
	{
		const unsigned int digit = *str - '0';
		if (result > (limit - digit) / 10u)
			return negative ? INT_MIN : INT_MAX;
		result = result * 10u + digit;
	}

	if (!negative)
		return static_cast<int>(result);
	return result == limit ? INT_MIN : -static_cast<int>(result);
}

float catof(const char* str)
{
	if (str == nullptr)
		return -1.0f;

	float result = 0.0f;
	float sign = 1.0f;
	int i = 0;

	while (str[i] == ' ')
		i++;

	if (str[i] == '-' || str[i] == '+')
	{
		sign = (str[i] == '-') ? -1.0f : 1.0f;
		i++;
	}

	while (str[i] >= '0' && str[i] <= '9')
	{
		result = result * 10.0f + (str[i] - '0');
		i++;
	}

	if (str[i] == '.')
		i++;

	float factor = 0.1f;
	while (str[i] >= '0' && str[i] <= '9')
	{
		result += (str[i] - '0') * factor;
		factor *= 0.1f;
		i++;
	}

	result *= sign;
	return result;
}
