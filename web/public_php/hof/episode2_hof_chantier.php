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

// The state of the temple or the sanctuary of a people in Episode 2: how far the whole and each of
// its parts are built. The steles of the camps open it:
// episode2_hof_chantier.php?race=fyros&faction=kami, and the client adds shard, user_login, lang
// and guild_name.

require_once __DIR__.'/hof_lib.php';

$params = hof_params();
$texts = require __DIR__.'/texts/hall_of_fame_'.$params['lang'].'.php';
$site = $texts['sites'][$params['faction']];

// The names of the parts in the templates of the generator, in the order of the texts
$parts = array(
	'karavan' => array('Socle', 'Colonne', 'Comble', 'Muraille', 'Revetement', 'Ornement', 'Statue', 'Justice'),
	'kami' => array('Racine', 'Tronc', 'Fibre', 'Ecorce', 'Feuille', 'Fleur', 'Symbole', 'Noyau'),
);

$done = hof_data($params, 'episode2_valeurs_craft');
$goals = hof_data($params, 'episode2_valeurs_seuils');
$percents = array();
if ($done !== null && $goals !== null)
{
	foreach ($parts[$params['faction']] as $part)
	{
		$name = $part.$params['race'];
		$goal = isset($goals['max'.$name]) ? (float)$goals['max'.$name] : 0.0;
		$amount = isset($done[$name]) ? (float)$done[$name] : 0.0;
		$percents[] = $goal > 0 ? min($amount, $goal) * 100 / $goal : 0;
	}
}

// Each act opens some of the parts: two in the first, two more in the second, three more in the
// third. The last part takes all three acts.
$act = isset($goals['noActe']) ? max(1, min(3, (int)$goals['noActe'])) : 1;
$shown = array(1 => array(0, 1, 7), 2 => array(0, 1, 2, 3, 7), 3 => array(0, 1, 2, 3, 4, 5, 6, 7));

hof_begin($texts['title']);
echo hof_page_tabs($texts, $params, 'site', 'total');
?>
<br>
<table cellspacing="10" width="100%" align="center">
<tr><td height="5" bgcolor="#101112"></td></tr>
<?php if (!$percents) { ?>
<tr><td align="center"><h2><?php echo h($texts['nothing']); ?></h2></td></tr>
<?php } else { ?>
<tr><td><table cellspacing="10" width="100%" align="center">
<tr><td width="25"></td><td width="300" valign="middle" align="right"><h2><?php echo h($site['progress']); ?></h2></td><td width="300" align="left"><?php echo hof_progress_bar(array_sum($percents) / count($percents), 25); ?></td><td width="25"></td></tr>
</table></td></tr>
<tr><td><table cellspacing="10" width="100%" align="center">
<?php foreach ($shown[$act] as $i) { ?>
<tr><td width="25"></td><td width="300" valign="middle" align="right"><?php echo $i == 7 ? '<b>'.h($site['parts'][$i]).'</b>' : h($site['parts'][$i]); ?>&nbsp;</td><td width="300" align="left"><?php echo hof_progress_bar($percents[$i], 10); ?></td><td width="25"></td></tr>
<?php } ?>
</table></td></tr>
<?php } ?>
<tr><td height="5" bgcolor="#101112"></td></tr>
</table>
<?php
hof_end();
