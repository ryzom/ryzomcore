// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2023-2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdnet.h"

#include "nel/net/login_cookie.h"
#include "nel/misc/system_random.h"

using namespace std;
using namespace NLMISC;


namespace NLNET {


/*
 * Comparison == operator
 */
bool operator== (const CLoginCookie &c1, const CLoginCookie &c2)
{
	nlassert (c1._Valid && c2._Valid);

	return c1._UserAddr==c2._UserAddr && c1._UserKey==c2._UserKey && c1._UserId==c2._UserId;
}

/*
 * Comparison != operator
 */
bool operator!= (const CLoginCookie &c1, const CLoginCookie &c2)
{
	return !(c1 == c2);
}

CLoginCookie::CLoginCookie(uint32 addr, uint32 id)
    : _Valid(false)
    , _UserAddr(addr)
    , _UserKey(0)
    , _UserId(id)
{
	// generates the key for this cookie; without one the cookie stays invalid, and whoever makes it refuses the login
	std::string error;
	if (generateKey(_UserKey, error))
		_Valid = true;
	else
		nlwarning("LC: no login cookie for user %u, the random source of the system fails: %s", id, error.c_str());
}

bool CLoginCookie::generateKey(uint32 &key, std::string &error)
{
	// The key is the part of a cookie that a client cannot work out, and the cookie lets its holder into the shard and the
	// Ring web pages as its user: the address hash and the user id beside the key are no secret. So all 32 bits of the
	// key come from the cryptographic random source of the system, and no key tells anything about another. Keys are not
	// unique, the user id tells cookies apart. Without the random source there is no key, and no cookie.
	return readSystemRandom(&key, (uint)sizeof(key), error);
}

} // NL.
