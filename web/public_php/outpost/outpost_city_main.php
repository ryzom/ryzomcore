<?php

// Ryzom Core - MMORPG Framework <http://ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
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

// The page of the stele of an outpost: its name, its founding, its challenge and its history.
// The primitives of the outposts open it: outpost_city_main.php?outpost_nbr=outpost_fyros_04
// The client adds its language. The texts exist in English, French and German; English is shown for
// any other language.

function h($text)
{
	return htmlspecialchars((string)$text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

$lang = (isset($_GET['lang']) && in_array($_GET['lang'], array('en', 'fr', 'de'), true)) ? $_GET['lang'] : 'en';
$texts = require __DIR__.'/texts/outposts_'.$lang.'.php';

header('Content-Type: text/html; charset=UTF-8');

$nbr = isset($_GET['outpost_nbr']) ? $_GET['outpost_nbr'] : '';
if (!is_string($nbr) || !isset($texts['outposts'][$nbr]))
{
	http_response_code(404);
	die('There is no such outpost');
}
list($name, $founded, $challenge, $history) = $texts['outposts'][$nbr];

?><!DOCTYPE html>
<html>
<head><title><?php echo h($texts['title']); ?></title></head>
<body bgcolor="#667788" text="#000000">
<table border="0" cellspacing="5">
<tr><td><h1><?php echo h($name); ?></h1></td></tr>
<tr><td><h4><?php echo h($founded); ?></h4></td></tr>
<tr><td><h4><?php echo h($challenge); ?></h4></td></tr>
<tr><td><?php echo h($history); ?></td></tr>
<tr><td height="10"></td></tr>
<tr><td><a href="<?php echo h('outpost_history.php?lang='.$lang); ?>"><?php echo h($texts['all']); ?></a></td></tr>
</table>
</body>
</html>
