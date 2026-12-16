#include "json.h"

#include <cstdlib>
#include <cstring>

namespace mq {

namespace {
const std::string empty_string;
const std::vector<Json> empty_array;
const std::vector<std::pair<std::string, Json>> empty_object;
} // namespace

const Json &Json::null_value()
{
	static const Json value;
	return value;
}

class JsonParser {
public:
	JsonParser(const char *text, size_t length) : p_(text), end_(text + length) {}

	bool parse(Json &out)
	{
		skip();
		if (!value(out))
			return false;
		skip();
		return true;
	}

	std::string error;

private:
	const char *p_;
	const char *end_;

	void skip()
	{
		while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t'))
			p_++;
	}

	bool fail(const char *what)
	{
		if (error.empty())
			error = what;
		return false;
	}

	static void utf8(std::string &s, uint32_t cp)
	{
		if (cp < 0x80) {
			s += (char)cp;
		} else if (cp < 0x800) {
			s += (char)(0xC0 | (cp >> 6));
			s += (char)(0x80 | (cp & 0x3F));
		} else if (cp < 0x10000) {
			s += (char)(0xE0 | (cp >> 12));
			s += (char)(0x80 | ((cp >> 6) & 0x3F));
			s += (char)(0x80 | (cp & 0x3F));
		} else {
			s += (char)(0xF0 | (cp >> 18));
			s += (char)(0x80 | ((cp >> 12) & 0x3F));
			s += (char)(0x80 | ((cp >> 6) & 0x3F));
			s += (char)(0x80 | (cp & 0x3F));
		}
	}

	uint32_t hex4()
	{
		uint32_t v = 0;
		for (int i = 0; i < 4 && p_ < end_; i++, p_++) {
			char c = *p_;
			v <<= 4;
			if (c >= '0' && c <= '9')
				v |= (uint32_t)(c - '0');
			else if (c >= 'a' && c <= 'f')
				v |= (uint32_t)(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F')
				v |= (uint32_t)(c - 'A' + 10);
		}
		return v;
	}

	bool string(std::string &s)
	{
		p_++;
		while (p_ < end_ && *p_ != '"') {
			if (*p_ == '\\') {
				p_++;
				if (p_ >= end_)
					break;
				char c = *p_++;
				switch (c) {
				case 'n': s += '\n'; break;
				case 't': s += '\t'; break;
				case 'r': s += '\r'; break;
				case 'b': s += '\b'; break;
				case 'f': s += '\f'; break;
				case 'u': {
					uint32_t cp = hex4();
					if (cp >= 0xD800 && cp < 0xDC00 && p_ + 1 < end_ && p_[0] == '\\' && p_[1] == 'u') {
						p_ += 2;
						uint32_t lo = hex4();
						cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
					}
					utf8(s, cp);
					break;
				}
				default: s += c; break;
				}
			} else {
				s += *p_++;
			}
		}
		if (p_ >= end_)
			return fail("unterminated string");
		p_++;
		return true;
	}

	bool value(Json &out)
	{
		if (p_ >= end_)
			return fail("unexpected end");
		char c = *p_;
		if (c == '{') {
			out.type_ = Json::Object;
			p_++;
			skip();
			if (p_ < end_ && *p_ == '}') {
				p_++;
				return true;
			}
			while (p_ < end_) {
				skip();
				if (p_ >= end_ || *p_ != '"')
					return fail("expected key");
				out.object_.emplace_back();
				if (!string(out.object_.back().first))
					return false;
				skip();
				if (p_ >= end_ || *p_ != ':')
					return fail("expected ':'");
				p_++;
				skip();
				if (!value(out.object_.back().second))
					return false;
				skip();
				if (p_ < end_ && *p_ == ',') {
					p_++;
					continue;
				}
				if (p_ < end_ && *p_ == '}') {
					p_++;
					return true;
				}
				return fail("expected ',' or '}'");
			}
			return fail("unterminated object");
		}
		if (c == '[') {
			out.type_ = Json::Array;
			p_++;
			skip();
			if (p_ < end_ && *p_ == ']') {
				p_++;
				return true;
			}
			while (p_ < end_) {
				skip();
				out.array_.emplace_back();
				if (!value(out.array_.back()))
					return false;
				skip();
				if (p_ < end_ && *p_ == ',') {
					p_++;
					continue;
				}
				if (p_ < end_ && *p_ == ']') {
					p_++;
					return true;
				}
				return fail("expected ',' or ']'");
			}
			return fail("unterminated array");
		}
		if (c == '"') {
			out.type_ = Json::String;
			return string(out.string_);
		}
		if (c == 't' && end_ - p_ >= 4 && !memcmp(p_, "true", 4)) {
			out.type_ = Json::Bool;
			out.number_ = 1;
			p_ += 4;
			return true;
		}
		if (c == 'f' && end_ - p_ >= 5 && !memcmp(p_, "false", 5)) {
			out.type_ = Json::Bool;
			out.number_ = 0;
			p_ += 5;
			return true;
		}
		if (c == 'n' && end_ - p_ >= 4 && !memcmp(p_, "null", 4)) {
			out.type_ = Json::Null;
			p_ += 4;
			return true;
		}
		if (c == '-' || (c >= '0' && c <= '9')) {
			char buf[64];
			size_t n = 0;
			while (p_ < end_ && n < sizeof buf - 1 &&
				(*p_ == '-' || *p_ == '+' || *p_ == '.' || *p_ == 'e' || *p_ == 'E' || (*p_ >= '0' && *p_ <= '9')))
				buf[n++] = *p_++;
			buf[n] = 0;
			out.type_ = Json::Number;
			out.number_ = strtod(buf, nullptr);
			return true;
		}
		if (c == 'N' || c == 'I') {
			// NaN or Infinity from Python's json.
			while (p_ < end_ && ((*p_ >= 'a' && *p_ <= 'z') || (*p_ >= 'A' && *p_ <= 'Z')))
				p_++;
			out.type_ = Json::Number;
			out.number_ = 0;
			return true;
		}
		return fail("unexpected character");
	}
};

Json Json::parse(const char *text, size_t length, std::string *error)
{
	JsonParser parser(text, length);
	Json out;
	if (!parser.parse(out) && error)
		*error = parser.error;
	return out;
}

double Json::num(double fallback) const
{
	if (type_ == Number || type_ == Bool)
		return number_;
	if (type_ == String && !string_.empty()) {
		char *end = nullptr;
		double v = strtod(string_.c_str(), &end);
		if (end && *end == 0)
			return v;
	}
	return fallback;
}

bool Json::b(bool fallback) const
{
	if (type_ == Bool || type_ == Number)
		return number_ != 0;
	return fallback;
}

const std::string &Json::str() const { return type_ == String ? string_ : empty_string; }

size_t Json::size() const
{
	if (type_ == Array)
		return array_.size();
	if (type_ == Object)
		return object_.size();
	return 0;
}

const Json &Json::operator[](size_t index) const
{
	if (type_ == Array && index < array_.size())
		return array_[index];
	return null_value();
}

const Json &Json::operator[](const char *key) const
{
	if (type_ == Object) {
		for (const auto &kv : object_)
			if (kv.first == key)
				return kv.second;
	}
	return null_value();
}

bool Json::has(const char *key) const
{
	if (type_ != Object)
		return false;
	for (const auto &kv : object_)
		if (kv.first == key)
			return true;
	return false;
}

const std::vector<std::pair<std::string, Json>> &Json::items() const
{
	return type_ == Object ? object_ : empty_object;
}

const std::vector<Json> &Json::elements() const { return type_ == Array ? array_ : empty_array; }

} // namespace mq
