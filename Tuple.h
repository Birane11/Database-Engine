#pragma once

#include <string>
#include <vector>
#include <cstring>
#include <cstdint>
#include <stdexcept>
#include "AST.h"

using namespace std;

/**
 * Tuple
 *
 * Converts a row (vector of string values) into a flat byte buffer
 * and back, according to a schema (vector<ColumnDef>).
 *
 * Serialization format:
 *   INT  column  → 4 bytes (int32_t)
 *   TEXT column  → 4 bytes (int32_t length) + N bytes (raw chars, no null terminator)
 *
 * Values are stored in schema order, back to back, with no padding.
 * This is what gets written into a heap page slot.
 */
namespace Tuple {

/**
 * Serialize `values` (one string per column, in schema order) into bytes.
 * INT columns: the string is parsed with std::stoi.
 * TEXT columns: stored as-is.
 */
inline vector<char> serialize(const vector<string>& values, const vector<ColumnDef>& schema)
{
    if (values.size() != schema.size()) 
    {
        throw runtime_error("Tuple::serialize — value count does not match schema");
    }

    vector<char> buf;

    for (size_t i = 0; i < schema.size(); ++i) 
    {
        const ColumnDef& col = schema[i];
        const string& val = values[i];

        if (col.type == DataType::INT) {
            int32_t n = stoi(val);
            const char* p = reinterpret_cast<const char*>(&n);
            buf.insert(buf.end(), p, p + sizeof(int32_t));
        } 
        else 
        { // TEXT
            int32_t len = static_cast<int32_t>(val.size());
            const char* lp = reinterpret_cast<const char*>(&len);
            buf.insert(buf.end(), lp, lp + sizeof(int32_t));
            buf.insert(buf.end(), val.begin(), val.end());
        }
    }

    return buf;
}

/**
 * Deserialize bytes back into a vector of string values, in schema order.
 * INT columns are converted back to their decimal string representation.
 */
inline vector<string> deserialize(const char* data, size_t len, const vector<ColumnDef>& schema)
{
    vector<std::string> values;
    size_t pos = 0;

    for (const ColumnDef& col : schema) 
    {
        if (col.type == DataType::INT) {
            if (pos + sizeof(int32_t) > len)
            {
                throw runtime_error("Tuple::deserialize — buffer underrun (INT)");
            }
            int32_t n;
            memcpy(&n, data + pos, sizeof(int32_t));
            pos += sizeof(int32_t);
            values.push_back(to_string(n));
        } 
        else 
        { // TEXT
            if (pos + sizeof(int32_t) > len)
            {
                throw std::runtime_error("Tuple::deserialize — buffer underrun (TEXT len)");
            }
            int32_t strLen;
            memcpy(&strLen, data + pos, sizeof(int32_t));
            pos += sizeof(int32_t);

            if (pos + static_cast<size_t>(strLen) > len)
            {
                throw std::runtime_error("Tuple::deserialize — buffer underrun (TEXT data)");
            }    
            values.emplace_back(data + pos, data + pos + strLen);
            pos += strLen;
        }
    }

    return values;
}

} // namespace Tuple