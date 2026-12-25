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

// The history of the outposts, in five chapters. Only the French original exists, so that is what
// every language gets. No stele opens this page yet; a primitive can: outpost_history.php

function h($text)
{
	return htmlspecialchars((string)$text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

$texts = require __DIR__.'/texts/history_fr.php';
$chapters = $texts['chapters'];
$current = (isset($_GET['chapter']) && is_string($_GET['chapter']) && isset($chapters[$_GET['chapter']])) ? $_GET['chapter'] : 'origine';

header('Content-Type: text/html; charset=UTF-8');

?><!DOCTYPE html>
<html lang="fr">
<head><title><?php echo h($texts['title']); ?></title></head>
<body bgcolor="#667788" text="#000000">
<h1><?php echo h($texts['title']); ?></h1>
<table border="1" cellspacing="5" width="100%">
<tr>
<?php foreach ($chapters as $chapter => $c) { ?>
<td align="center"><?php echo $chapter === $current ? h($c['label']) : '<a href="outpost_history.php?chapter='.$chapter.'">'.h($c['label']).'</a>'; ?></td>
<?php } ?>
</tr>
<tr><td colspan="<?php echo count($chapters); ?>">
<p align="center"><b><?php echo h($chapters[$current]['title']); ?></b></p>
<?php foreach ($chapters[$current]['text'] as $paragraph) { ?>
<p><?php echo h($paragraph); ?></p>
<?php } ?>
</td></tr>
</table>
</body>
</html>
