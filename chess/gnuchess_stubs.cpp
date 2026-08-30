// chess/gnuchess_stubs.cpp — stub definitions for GNU Chess symbols
// that are normally provided by engine/main.cpp (the standalone
// engine's main()), which we don't link.
//
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// engine/main.cpp in upstream GNU Chess defines the stdin/stdout pipe
// descriptors that engine/util.cpp, engine/posix.cpp, and
// engine/protocol.cpp use. We don't link main.cpp (it has its own
// int main()), but we still need the data symbols — otherwise the
// linker complains about undefined references to pipefd_a2e_0_stream
// / pipefd_e2a_1_stream / pipefd_a2e.
//
// We don't actually USE the pipe-based I/O paths (chess/engine_gnuchess.cpp
// drives the engine directly via engine::search()), so the stubs are
// harmless: they're never dereferenced. They just satisfy the linker.

#include <stdio.h>
#include <new>

namespace engine {
    FILE* pipefd_a2e_0_stream = nullptr;
    FILE* pipefd_e2a_1_stream = nullptr;
}  // namespace engine

// Non-namespace global — engine/posix.cpp references it as a bare
// `pipefd_a2e` symbol. Match the type from upstream main.cpp:
// `int pipefd_a2e[2]`.
int pipefd_a2e[2] = { -1, -1 };

// C++14 sized-deallocation ABI fallback.
//
// gcc 14.4 (in koxtoolchain) enables `-fsized-deallocation` by
// default for C++14 and later. When chess/*.o (built with C++14) do
// `delete ptr`, the compiler emits a call to the sized variant
// `operator delete(void*, std::size_t)` and additionally a call to
// the unsized `operator delete(void*)`. The sized variant is normally
// provided by libstdc++, but the link of chess/*.o happens *before*
// libgnuchess.a pulls in its references, and in some configurations
// (when the size is only used by an inline `delete` site that the
// compiler decided to emit unconditionally) the unsized symbol
// resolution fails to find the sized one and the link breaks.
//
// Providing an explicit sized-deallocation operator here guarantees
// resolution regardless of link order. It's a one-liner that just
// forwards to the unsized global operator. C++14 [basic.stc.dynamic]
// allows the user program to replace this global operator.
//
// We use the C++14 mangling: `_ZdlPvj` (void, size_t). Declared with
// the matching `void operator delete(void*, std::size_t)` signature
// so the compiler treats it as the global sized-deallocation operator.
void operator delete(void* ptr, std::size_t) noexcept {
    ::operator delete(ptr);
}
