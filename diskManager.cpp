#include "diskManager.h"

#include <stdexcept>
#include <cstring>
#include <sys/stat.h>
#include <fstream>

using namespace std;

diskManager::diskManager(const string& db_file) : db_file(db_file)
{
    // Open with in+out+binary. If file doesn't exist, create it first
    db_io.open(db_file, ios::in | ios::out | ios::binary);
    if(!db_io.is_open())
    {
        // File doesn't exist yet — create it
        db_io.open(db_file, ios::out | ios::binary);
        db_io.close();
        db_io.open(db_file, ios::in | ios::out | ios::binary);
    }
    if(!db_io.is_open())
    {
        throw runtime_error("Cannot open database file: " + db_file);
    }

    // Calculate how many full pages already exist in the file
    db_io.seekg(0, ios::end);
    const streamsize fileSize = db_io.tellg();
    numPages = static_cast<uint32_t>(fileSize / PAGE_SIZE);
}

diskManager::~diskManager()
{
    if(db_io.is_open())
    {
        db_io.flush();
        db_io.close();
    }
}

void diskManager::writePage(page_id_t pageId, const char* data)
{
    scoped_lock lock(io_latch);

    // Byte offset is simply page_id * PAGE_SIZE
    streamoff offset = static_cast<streamoff>(pageId) * PAGE_SIZE;

    db_io.seekp(offset);
    if(db_io.fail())
    {
        throw runtime_error("diskManager::writePage - seekp failed");
    }

    db_io.write(data, PAGE_SIZE);
    if(db_io.fail())
    {
        throw runtime_error("diskManager::writePage - write failed");
    }

    // Flush to OS buffer
    db_io.flush();

    // If we wrote beyond current known page count, update it
    if(static_cast<uint32_t>(pageId) >= numPages)
    {
        numPages = static_cast<uint32_t>(pageId) + 1;
    }
}

void diskManager::readPage(page_id_t pageId, char* data)
{
    scoped_lock lock(io_latch);

    if(static_cast<uint32_t>(pageId) >= numPages)
    {
        throw runtime_error("diskManager::readPage - pageID " + to_string(pageId) + " out of range (numPages=" + to_string(numPages) + ")");
    }

    const streamoff offset = static_cast<streamoff>(pageId) * PAGE_SIZE;

    db_io.seekg(offset);
    if(db_io.fail())
    {
        throw runtime_error("diskManager::readPage - seekg failed");
    }

    db_io.read(data, PAGE_SIZE);

    // If we hit EOF before reading PAGE_SIZE bytes, zero-fill the rest.
    // This handles the edge case where the last page was partially written.
    const std::streamsize bytes_read = db_io.gcount();
    if (bytes_read < PAGE_SIZE) 
    {
        std::memset(data + bytes_read, 0, PAGE_SIZE - bytes_read);
        db_io.clear(); // clear EOF flag so future operations work
    }
}

page_id_t diskManager::allocatePage()
{
    scoped_lock lock(io_latch);
    // Simply hand out the next page id. The bytes on disk will be
    // initialized to zero when write_page is first called (or on read
    // if the file hasn't grown there yet)
    return static_cast<page_id_t>(numPages++);
}


