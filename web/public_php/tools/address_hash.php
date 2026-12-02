<?php

/*
 * The first field of the login cookie (ryzomId, and the session cookie of the
 * in-game mail and forum pages) is CInetAddress::hash32() of the address the
 * login came from. These recompute it from the address of a request, so a page
 * can refuse a cookie that comes from another address.
 *
 * Functions only.
 */

// NLMISC::lowbias32 (hash-prospector variant), 32-bit unsigned throughout
function lowbias32($x)
{
	$x = ($x ^ ($x >> 16)) & 0xFFFFFFFF;
	$x = ($x * 0x21f0aaad) & 0xFFFFFFFF;
	$x = ($x ^ ($x >> 15)) & 0xFFFFFFFF;
	$x = ($x * 0x735a2d97) & 0xFFFFFFFF;
	$x = ($x ^ ($x >> 15)) & 0xFFFFFFFF;
	return $x;
}

// CInetAddress(ipStr).hash32() as the login service computes it when it
// builds the cookie: the address stored as an IPv4-mapped IPv6 address,
// mixed 32 bits at a time (little endian) through lowbias32, then one
// final round folding in the port -- always 0 for a bare address string.
// Returns false when the address does not parse.
function addressHash32($ipStr)
{
	$bin = @inet_pton((string)$ipStr);
	if ($bin === false)
		return false;
	if (strlen($bin) == 4)
		$bin = str_repeat("\x00", 10)."\xff\xff".$bin;
	$h = 0;
	for ($i = 0; $i < 16; $i += 4)
	{
		$chunk = ord($bin[$i]) | (ord($bin[$i+1]) << 8) | (ord($bin[$i+2]) << 16) | (ord($bin[$i+3]) << 24);
		$h = lowbias32($h ^ $chunk);
	}
	return lowbias32($h); // ^ port, which is 0 here
}

/* end of file */
