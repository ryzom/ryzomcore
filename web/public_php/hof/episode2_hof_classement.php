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

// The rankings of Episode 2: the players and the guilds that did the most for the temples and the
// sanctuaries, by craft, harvest or fight; of all, of a faction, of a site, or of the current act at
// a site. The tabs of episode2_hof_chantier.php open it.

require_once __DIR__.'/hof_lib.php';

$params = hof_params();
$type = hof_param('type', array('craft', 'harvest', 'fight'));
$ranking = hof_param('tableau', array('total', 'faction', 'site', 'act'), 'total');
$texts = require __DIR__.'/texts/hall_of_fame_'.$params['lang'].'.php';
$race = $params['race'];
$faction = $params['faction'];

$goals = hof_data($params, 'episode2_valeurs_seuils');
$act = isset($goals['noActe']) ? max(1, min(3, (int)$goals['noActe'])) : 1;

// The rows of a ranking in the figures of the generator: name, faction and score, best first.
// $guild is 'guild_' for the guilds and empty for the players.
function hof_rows($params, $type, $ranking, $act, $guild)
{
	$race = $params['race'];
	$faction = $params['faction'];
	// the names of the templates and of the lists in them
	$list = 'Top10_Best_'.($guild ? 'Guild_' : '');
	$typeName = array('craft' => 'Craft', 'harvest' => 'Harvest', 'fight' => 'Kill');
	$typeName = $typeName[$type];
	switch ($ranking)
	{
	case 'faction':
		$file = 'episode2_top10_faction_'.$guild.$type;
		$lists = array($faction => $list.'faction_'.$typeName.'_'.$faction);
		break;
	case 'site':
		$file = 'episode2_top10_faction_'.$guild.$type.'_'.$race;
		$lists = array($faction => $list.$typeName.'_'.$race.'_'.$faction);
		break;
	case 'act':
		$file = 'episode2_top10_faction_acte_'.$guild.$type.'_'.$race;
		$lists = array($faction => $list.$typeName.'_'.$race.'_'.$faction.'_Acte'.$act);
		break;
	default:
		$file = 'episode2_top10_'.$guild.$type;
		$lists = array('kami' => $list.$typeName.'_kami', 'karavan' => $list.$typeName.'_karavan');
		break;
	}

	$data = hof_data($params, $file);
	$rows = array();
	foreach ($lists as $listFaction => $name)
	{
		if (!isset($data['nom_'.$name], $data['score_'.$name]))
			continue;
		foreach ($data['nom_'.$name] as $i => $rowName)
			$rows[] = array($rowName, ucfirst($listFaction), isset($data['score_'.$name][$i]) ? (int)$data['score_'.$name][$i] : 0, count($rows));
	}
	// two lists become one: the best first, and equal scores as they stood
	if (count($lists) > 1)
		usort($rows, function($a, $b) { return $a[2] !== $b[2] ? ($a[2] > $b[2] ? -1 : 1) : $a[3] - $b[3]; });
	return $rows;
}

$words = array_merge($texts['workers'][$type], $texts['cities'][$race], $texts['acts'][$act]);
$lines = array();
foreach ($texts['ranking_texts'][$ranking][$faction] as $name => $text)
	$lines[$name] = h(strtr($text, $words));

$tabs = array();
foreach ($texts['rankings'] as $id => $label)
	$tabs[$id] = array($label, hof_link('episode2_hof_classement.php', $params + array('type' => $type, 'tableau' => $id), $label));

hof_begin($texts['title']);
?>
<table width="825">
<tr><td><?php echo hof_page_tabs($texts, $params, $type, $ranking); ?></td></tr>
<tr><td height="5" bgcolor="#101112"></td></tr>
<tr><td height="20"></td></tr>
<tr><td align="center"><h1><?php echo h($texts['heading'][$type]); ?></h1></td></tr>
<tr><td><?php echo hof_tabs($tabs, $ranking, 'h5', 90, 10, 100); ?></td></tr>
<?php
foreach (array('players' => '', 'guilds' => 'guild_') as $who => $guild)
{
	// a guild comes with underscores for the spaces of its name
	$own = $guild ? str_replace('_', ' ', $params['guild_name']) : $params['user_login'];
?>
<tr><td height="5" bgcolor="#101112"></td></tr>
<tr><td height="20"></td></tr>
<tr><td valign="middle" align="center"><table border="0" align="center">
<tr><td align="center" valign="top"><h2><?php echo h($guild ? $texts['guilds'] : $texts['players'][$type]); ?></h2></td></tr>
<tr><td height="30"></td></tr>
<tr><td align="center" valign="top"><h2><?php echo $lines['title']; ?></h2></td></tr>
<tr><td valign="middle" align="center"><h3><?php echo $lines[$who]; ?></h3></td></tr>
</table></td></tr>
<tr><td height="10"></td></tr>
<tr><td align="center"><?php echo $lines[$who.'_text']; ?></td></tr>
<tr><td height="10"></td></tr>
<tr><td align="center"><?php echo hof_score_table($texts, $params, hof_rows($params, $type, $ranking, $act, $guild), $own); ?></td></tr>
<tr><td height="20"></td></tr>
<?php
}
?>
</table>
<?php
hof_end();
