// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#ifndef NL_SYSTEM_RANDOM_H
#define NL_SYSTEM_RANDOM_H

#include "types_nl.h"

#include <string>

namespace NLMISC {

/** Fills the buffer with size bytes from the cryptographic random source of the operating system: RtlGenRandom on
 * Windows, the getrandom system call on Linux (/dev/urandom on a kernel without it), /dev/urandom elsewhere. It is for
 * what others must not guess, such as keys and secrets, which rand(), CRandom and std::random_device do not promise.
 * It may be called from any thread.
 * False with the reason in error when the source cannot give them all: the buffer then holds nothing to use, and the
 * caller fails rather than take a weaker source.
 */
bool readSystemRandom(void *buffer, uint size, std::string &error);

} // NLMISC

#endif // NL_SYSTEM_RANDOM_H

/* End of system_random.h */
