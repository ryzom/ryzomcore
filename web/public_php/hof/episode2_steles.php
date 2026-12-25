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

// The steles of the camps of Episode 2: ten texts about the faith and the people of the camp.
// The primitives open it: episode2_steles.php?race=fyros&faction=kami, and the client adds lang.

function h($text)
{
	return htmlspecialchars((string)$text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

function stele_param($name, $values, $default = null)
{
	if (isset($_GET[$name]) && in_array($_GET[$name], $values, true))
		return $_GET[$name];
	if ($default !== null)
		return $default;
	http_response_code(404);
	die('There is no such stele');
}

$race = stele_param('race', array('fyros', 'matis', 'tryker', 'zorai'));
$faction = stele_param('faction', array('kami', 'karavan'));
$lang = stele_param('lang', array('en', 'fr', 'de'), 'en');
// 0 is the page the stele opens with
$page = (int)stele_param('page_en_cours', array('0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10'), '0');

$texts = require __DIR__.'/texts/steles_'.$faction.'_'.$lang.'.php';
$color = $faction === 'kami' ? '#1A807F' : '#922121';

// the title and the text of each page; the eighth is about the people of the camp
$pages = array();
for ($i = 1; $i <= 10; ++$i)
	$pages[$i] = $texts['texts'][$i == 8 ? '8'.$race : $i];

// The texts hold the line breaks and the indents of their paragraphs. In many of them the indent of
// the first paragraph is not opened and that of the last one not closed.
$text = $page ? $pages[$page][1] : $texts['choose'];
if ($page && strncmp($text, '<ul>', 4) !== 0)
	$text = '<ul>'.$text;
if ($page && substr($text, -5) !== '</ul>')
	$text .= '</ul>';

header('Content-Type: text/html; charset=UTF-8');

?><!DOCTYPE html>
<html>
<head><title><?php echo h($texts['title']); ?></title></head>
<body bgcolor="#30353A">
<table height="365">
<tr><td height="15"></td></tr>
<tr><td width="200" align="center"><h1><?php echo h($texts['heading']); ?></h1></td></tr>
<tr><td height="30"></td></tr>
<tr><td><table>
<tr><td height="10" bgcolor="#101112"></td><td height="10" bgcolor="#101112"></td><td height="10" bgcolor="#101112"></td><td height="10" bgcolor="#101112"></td><td height="10" bgcolor="#101112"></td></tr>
<tr><td width="10" height="328" bgcolor="#101112"></td><td valign="top"><table height="285" align="center">
<?php foreach ($pages as $i => $p) { ?>
<tr><td bgcolor="<?php echo $color; ?>" valign="middle" height="30" align="center" width="290"><h4><?php
	if ($i === $page)
		echo h($p[0]);
	else
		echo '<a href="'.h('episode2_steles.php?lang='.$lang.'&page_en_cours='.$i.'&faction='.$faction.'&race='.$race).'">'.h($p[0]).'</a>';
?></h4></td></tr>
<tr><td height="<?php echo $i == 10 ? 10 : 2; ?>" bgcolor="#101112"></td></tr>
<?php } ?>
<tr><td height="150"></td></tr>
</table></td><td width="10" bgcolor="#101112"></td><td width="500" align="center" valign="top"><table>
<tr><td height="15"></td></tr>
<?php if ($page) { ?>
<tr><td align="center" height="10"><h2><?php echo h($pages[$page][0]); ?></h2><br></td></tr>
<?php } ?>
<tr><td height="255" align="center" valign="top"><table><tr><td width="20"></td><td><?php echo $text; ?></td><td width="20"></td></tr></table></td></tr>
</table></td><td width="10" bgcolor="#101112"></td></tr>
<tr><td height="10"></td><td height="10"></td><td height="10" bgcolor="#101112"></td><td bgcolor="#101112"></td><td bgcolor="#101112"></td></tr>
</table></td></tr>
</table>
</body>
</html>
