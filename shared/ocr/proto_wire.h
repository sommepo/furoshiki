// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The little of the protocol buffers' wire format the Screen AI and Google Lens engines need:
// writing a message field by field, and reading a message's fields by number. No runtime, no
// generated code. Internal to shared/ocr.

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace Ocr::Proto {

class Writer {
public:
    Writer& Varint(int field, uint64_t value) {
        Key(field, 0);
        Raw(value);
        return *this;
    }
    Writer& Bytes(int field, std::string_view value) {
        Key(field, 2);
        Raw(value.size());
        out.append(value.data(), value.size());
        return *this;
    }
    Writer& Float(int field, float value) {
        Key(field, 5);
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        for (int i = 0; i < 4; ++i) {
            out.push_back(static_cast<char>((bits >> (8 * i)) & 0xff));
        }
        return *this;
    }
    Writer& Message(int field, const Writer& value) {
        return Bytes(field, value.out);
    }
    [[nodiscard]] const std::string& Data() const {
        return out;
    }

private:
    void Raw(uint64_t value) {
        while (value >= 0x80) {
            out.push_back(static_cast<char>((value & 0x7F) | 0x80));
            value >>= 7;
        }
        out.push_back(static_cast<char>(value));
    }
    void Key(int field, int type) {
        Raw((static_cast<uint64_t>(field) << 3) | static_cast<uint64_t>(type));
    }
    std::string out;
};

/// One field: its number, wire type and value (a number for types 0, 1 and 5, bytes for 2).
struct Field {
    int number{};
    int type{};
    uint64_t number_value{};
    std::string_view bytes;
};

/// The fields of `data` in order; false where it is cut short or has a type this does not read.
inline bool Fields(std::string_view data, std::vector<Field>& out) {
    size_t at = 0;
    auto varint = [&](uint64_t& value) {
        value = 0;
        for (int shift = 0; at < data.size() && shift < 64; shift += 7) {
            const auto byte = static_cast<uint8_t>(data[at++]);
            value |= static_cast<uint64_t>(byte & 0x7F) << shift;
            if (!(byte & 0x80)) {
                return true;
            }
        }
        return false;
    };
    while (at < data.size()) {
        uint64_t key = 0;
        if (!varint(key)) {
            return false;
        }
        Field field;
        field.number = static_cast<int>(key >> 3);
        field.type = static_cast<int>(key & 7);
        switch (field.type) {
        case 0:
            if (!varint(field.number_value)) {
                return false;
            }
            break;
        case 1:
        case 5: {
            const size_t size = field.type == 1 ? 8 : 4;
            if (at + size > data.size()) {
                return false;
            }
            for (size_t i = 0; i < size; ++i) {
                field.number_value |= static_cast<uint64_t>(static_cast<uint8_t>(data[at + i])) << (8 * i);
            }
            at += size;
            break;
        }
        case 2: {
            uint64_t length = 0;
            if (!varint(length) || length > data.size() - at) {
                return false;
            }
            field.bytes = data.substr(at, static_cast<size_t>(length));
            at += static_cast<size_t>(length);
            break;
        }
        default:
            return false;
        }
        out.push_back(field);
    }
    return true;
}

/// A message's fields, looked up by number.
class Reader {
public:
    explicit Reader(std::string_view data) {
        ok = Fields(data, fields);
    }
    [[nodiscard]] bool Ok() const {
        return ok;
    }
    [[nodiscard]] std::vector<std::string_view> All(int number) const {
        std::vector<std::string_view> found;
        for (const Field& field : fields) {
            if (field.number == number && field.type == 2) {
                found.push_back(field.bytes);
            }
        }
        return found;
    }
    [[nodiscard]] std::string_view Bytes(int number) const {
        for (const Field& field : fields) {
            if (field.number == number && field.type == 2) {
                return field.bytes;
            }
        }
        return {};
    }
    [[nodiscard]] bool Has(int number) const {
        for (const Field& field : fields) {
            if (field.number == number) {
                return true;
            }
        }
        return false;
    }
    [[nodiscard]] int64_t Int(int number) const {
        for (const Field& field : fields) {
            if (field.number == number && field.type == 0) {
                return static_cast<int64_t>(field.number_value);
            }
        }
        return 0;
    }
    [[nodiscard]] float Float(int number) const {
        for (const Field& field : fields) {
            if (field.number == number && field.type == 5) {
                const auto bits = static_cast<uint32_t>(field.number_value);
                float value;
                std::memcpy(&value, &bits, sizeof value);
                return value;
            }
        }
        return 0.0f;
    }

private:
    std::vector<Field> fields;
    bool ok{};
};

} // namespace Ocr::Proto
