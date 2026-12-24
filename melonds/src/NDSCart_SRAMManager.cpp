/*
    Copyright 2016-2021 Arisotura

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <algorithm> // Reader fork
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include "state_file.h" // cores/libretro
#include "NDSCart_SRAMManager.h"
#include "Platform.h"

namespace NDSCart_SRAMManager
{
Platform::Thread* FlushThread;
bool FlushThreadRunning;
Platform::Mutex* SecondaryBufferLock;

char Path[1024];

u8* Buffer;
u32 Length;

u8* SecondaryBuffer;
u32 SecondaryBufferLength;

time_t TimeAtLastFlushRequest;

// We keep versions in case the user closes the application before
// a flush cycle is finished.
u32 PreviousFlushVersion;
u32 FlushVersion;

// Reader fork: see NDSCart_SRAMManager.h.
bool LoadFailed;
bool WriteFailed;

void FlushThreadFunc();

bool Init()
{
#ifndef __LIBRETRO__
    SecondaryBufferLock = Platform::Mutex_Create();
#endif

    return true;
}

void DeInit()
{
#ifndef __LIBRETRO__
    if (FlushThreadRunning)
    {
        FlushThreadRunning = false;
        Platform::Thread_Wait(FlushThread);
        Platform::Thread_Free(FlushThread);
        FlushSecondaryBuffer();
    }
#endif

    if (SecondaryBuffer) delete[] SecondaryBuffer;
    SecondaryBuffer = NULL;

    // Reader fork: nothing of this game is left for the next one's Setup to write. A write that
    // failed leaves the versions apart, and Setup would write this file from no buffer.
    SecondaryBufferLength = 0;
    Buffer = NULL;
    Length = 0;
    Path[0] = '\0';
    FlushVersion = 0;
    PreviousFlushVersion = 0;
    TimeAtLastFlushRequest = 0;
    WriteFailed = false;

    Platform::Mutex_Free(SecondaryBufferLock);
}

void Setup(const char* path, u8* buffer, u32 length)
{
    // Flush SRAM in case there is unflushed data from previous state.
    FlushSecondaryBuffer();

#ifndef __LIBRETRO__
    Platform::Mutex_Lock(SecondaryBufferLock);
#endif

    strncpy(Path, path, 1023);
    Path[1023] = '\0';

    Buffer = buffer;
    Length = length;

    if(SecondaryBuffer) delete[] SecondaryBuffer; // Delete secondary buffer, there might be previous state.

    SecondaryBuffer = new u8[length];
    SecondaryBufferLength = length;

    FlushVersion = 0;
    PreviousFlushVersion = 0;
    TimeAtLastFlushRequest = 0;
    WriteFailed = false; // Reader fork

#ifndef __LIBRETRO__
    Platform::Mutex_Unlock(SecondaryBufferLock);

    if (path[0] != '\0')
    {
        FlushThread = Platform::Thread_Create(FlushThreadFunc);
        FlushThreadRunning = true;
    }
#endif
}

void RequestFlush()
{
#ifndef __LIBRETRO__
    Platform::Mutex_Lock(SecondaryBufferLock);
#endif
    printf("NDS SRAM: Flush requested\n");
    memcpy(SecondaryBuffer, Buffer, Length);
    FlushVersion++;
    TimeAtLastFlushRequest = time(NULL);
#ifndef __LIBRETRO__
    Platform::Mutex_Unlock(SecondaryBufferLock);
#endif
}

#ifndef __LIBRETRO__
void FlushThreadFunc()
{
    for (;;)
    {
        Platform::Sleep(100 * 1000); // 100ms

        if (!FlushThreadRunning) return;

        // We debounce for two seconds after last flush request to ensure that writing has finished.
        if (TimeAtLastFlushRequest == 0 || difftime(time(NULL), TimeAtLastFlushRequest) < 2)
        {
            continue;
        }

        FlushSecondaryBuffer();
    }
}
#else
void Flush()
{
    if (TimeAtLastFlushRequest != 0 && difftime(time(NULL), TimeAtLastFlushRequest) > 2)
    {
        FlushSecondaryBuffer();
    }
}
#endif

// Reader fork: a save is read whole or not at all. A file that is there and cannot be opened
// or read to its end (another program has it locked, a cloud folder's file is not on this
// computer) is tried again for a second.
bool ReadFile(const char* path, u8* dst, u32 length)
{
    const std::filesystem::path file = std::filesystem::u8path(path);
    for (int tries = 0; tries < 10; tries++)
    {
        if (tries > 0) std::this_thread::sleep_for(std::chrono::milliseconds(100));

        std::error_code error;
        if (std::filesystem::status(file, error).type() == std::filesystem::file_type::not_found) return true;
        const std::uintmax_t size = std::filesystem::file_size(file, error);
        if (error) continue;
        const std::streamsize wanted = (std::streamsize)std::min<std::uintmax_t>(size, length);
        std::ifstream in(file, std::ios::binary);
        if (!in) continue;
        if (wanted > 0) in.read((char*)dst, wanted);
        if (in && (wanted == 0 || in.gcount() == wanted)) return true;
    }
    return false;
}

// Reader fork: the save is written beside its file and takes the file's place only when all of
// it was written, so that a full disk or a crash leaves the save of before.
static bool WriteFile()
{
    if (Path[0] == '\0' || SecondaryBufferLength == 0) return true;

    std::filesystem::path file = std::filesystem::u8path(Path);
    // A link to a save kept in another folder stays a link.
    std::error_code error;
    if (std::filesystem::is_symlink(file, error))
    {
        const std::filesystem::path target = std::filesystem::weakly_canonical(file, error);
        if (!error) file = target;
    }
    std::string why;
    return ReaderCore::StateFile::Write(file, SecondaryBuffer, SecondaryBufferLength, why);
}

void FlushSecondaryBuffer(u8* dst, s32 dstLength)
{
    // When flushing to a file, there's no point in re-writing the exact same data.
    if (!dst && !NeedsFlush()) return;
    // When flushing to memory, we don't know if dst already has any data so we only check that we CAN flush.
    if (dst && dstLength < SecondaryBufferLength) return;
    if (!SecondaryBuffer) return; // Reader fork: no game's save is held

#ifndef __LIBRETRO__
    Platform::Mutex_Lock(SecondaryBufferLock);
#endif
    if (dst)
    {
        memcpy(dst, SecondaryBuffer, SecondaryBufferLength);
    }
    else
    {
        // Reader fork: a save that could not be written is still to be written, and is tried
        // again as after a new request.
        WriteFailed = !WriteFile();
        if (WriteFailed)
        {
            TimeAtLastFlushRequest = time(NULL);
#ifndef __LIBRETRO__
            Platform::Mutex_Unlock(SecondaryBufferLock);
#endif
            return;
        }
        printf("NDS SRAM: Written\n");
    }
    PreviousFlushVersion = FlushVersion;
    TimeAtLastFlushRequest = 0;
#ifndef __LIBRETRO__
    Platform::Mutex_Unlock(SecondaryBufferLock);
#endif
}

bool NeedsFlush()
{
    return FlushVersion != PreviousFlushVersion;
}

void UpdateBuffer(u8* src, s32 srcLength)
{
    if (!src || srcLength != Length) return;

    // should we create a lock for the primary buffer? this method is not intended to be called from a secondary thread in the way Flush is
    memcpy(Buffer, src, srcLength);
    Platform::Mutex_Lock(SecondaryBufferLock);
    memcpy(SecondaryBuffer, src, srcLength);
    Platform::Mutex_Unlock(SecondaryBufferLock);

    PreviousFlushVersion = FlushVersion;
}
}
