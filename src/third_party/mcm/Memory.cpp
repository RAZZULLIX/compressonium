/* Compressonium modifications Copyright (c) 2026 LABORATORI RAZZULLIX SRL
   <https://laboratorirazzullix.it>. Released under GPL-3.0-or-later.
   See COPYRIGHT and THIRD_PARTY_NOTICES.md. */
/*	MCM file compressor

  Copyright (C) 2013, Google Inc.
  Authors: Mathieu Chartier

  LICENSE

    This file is part of the MCM file compressor.

    MCM is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    MCM is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with MCM.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <cstdlib>
#include <cstring>

#include "Memory.hpp"
#include "Util.hpp"

#if defined(__linux__)
#include <sys/mman.h>
#endif

MemMap::MemMap() : storage(nullptr), size(0) {

}

MemMap::~MemMap() {
  release();
}

void MemMap::resize(size_t bytes) {
  if (bytes == size) {
    if (size && storage) {
      std::fill(reinterpret_cast<uint8_t*>(storage), reinterpret_cast<uint8_t*>(storage) + size, 0);
    }
    return;
  }
  release();
  size = bytes;
  if (bytes == 0) {
    storage = nullptr;
    return;
  }
#if defined(__linux__)
  void* p = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED) {
    storage = nullptr;
    size = 0;
    return;
  }
  storage = p;
#ifdef MADV_HUGEPAGE
  // Back the multi-GB context/match tables with transparent huge pages.
  // MCM performs random per-bit hash lookups; 2 MiB pages cut TLB misses.
  (void)::madvise(storage, bytes, MADV_HUGEPAGE);
#endif
#elif defined(WIN32)
  storage = (void*)VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
  storage = std::calloc(1, bytes);
#endif
}

void MemMap::release() {
  if (storage != nullptr) {
#if defined(__linux__)
    ::munmap(storage, size);
#elif defined(WIN32)
    BOOL result = VirtualFree((LPVOID)storage, size, MEM_DECOMMIT);
#else
    std::free(storage);
#endif
    storage = nullptr;
  }
  size = 0;
}

void MemMap::zero() {
#if defined(__linux__)
  if (storage && size) {
    ::madvise(storage, size, MADV_DONTNEED);
  }
#elif defined(WIN32)
  storage = (void*)VirtualAlloc(storage, size, MEM_RESET, PAGE_READWRITE);
#else
  std::memset(storage, 0, size);
#endif
}
