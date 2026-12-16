// A small JSON reader for the converter's scene files.
#pragma once

#include <cstdint>
#include <memory>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace mq {

class Json {
public:
	enum Type : uint8_t { Null, Bool, Number, String, Array, Object };

	Json() = default;
	static Json parse(const char *text, size_t length, std::string *error = nullptr);
	// A number or string value, for message arguments.
	static Json of(double v)
	{
		Json j;
		j.type_ = Number;
		j.number_ = v;
		return j;
	}
	static Json of(const std::string &v)
	{
		Json j;
		j.type_ = String;
		j.string_ = v;
		return j;
	}

	// An object, for message arguments with several values.
	static Json object_of(std::initializer_list<std::pair<std::string, Json>> items)
	{
		Json j;
		j.type_ = Object;
		j.object_.assign(items.begin(), items.end());
		return j;
	}

	Type type() const { return type_; }
	bool is_null() const { return type_ == Null; }
	bool is_array() const { return type_ == Array; }
	bool is_object() const { return type_ == Object; }
	bool is_number() const { return type_ == Number; }
	bool is_string() const { return type_ == String; }

	double num(double fallback = 0) const;
	float f(float fallback = 0) const { return (float)num(fallback); }
	int i(int fallback = 0) const { return (int)num(fallback); }
	bool b(bool fallback = false) const;
	const std::string &str() const;
	const char *c_str() const { return str().c_str(); }

	size_t size() const;
	const Json &operator[](size_t index) const;
	const Json &operator[](const char *key) const;
	const Json &get(const char *key) const { return (*this)[key]; }
	bool has(const char *key) const;
	const std::vector<std::pair<std::string, Json>> &items() const;
	const std::vector<Json> &elements() const;

	static const Json &null_value();

private:
	friend class JsonParser;
	Type type_ = Null;
	double number_ = 0;
	std::string string_;
	std::vector<Json> array_;
	std::vector<std::pair<std::string, Json>> object_;
};

} // namespace mq
