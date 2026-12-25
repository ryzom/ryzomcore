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

// What the pages of the halls of fame of Episode 2 share.
//
// The mail forum service writes the figures: it reads the templates of hof/hdt and writes a file of
// data from each of them to the folder of the shard in the web storage. Until it has written them,
// and on a shard where Episode 2 was never set up, the pages say that there is nothing yet.
// The names in these files are as the players wrote them.

require_once dirname(__DIR__).'/config.php';

function h($text)
{
	return htmlspecialchars((string)$text, ENT_QUOTES | ENT_SUBSTITUTE, 'UTF-8');
}

// A parameter of the address that has to be one of the known values. Without a default the page
// cannot do without it.
function hof_param($name, $values, $default = null)
{
	if (isset($_GET[$name]) && in_array($_GET[$name], $values, true))
		return $_GET[$name];
	if ($default !== null)
		return $default;
	http_response_code(404);
	die('There is no such hall of fame');
}

function hof_text_param($name)
{
	return (isset($_GET[$name]) && is_string($_GET[$name])) ? substr($_GET[$name], 0, 256) : '';
}

// What the client sends, and what the links between the pages hand on
function hof_params()
{
	$shard = hof_text_param('shard');
	return array(
		'lang' => hof_param('lang', array('en', 'fr', 'de'), 'en'),
		'race' => hof_param('race', array('fyros', 'matis', 'tryker', 'zorai')),
		'faction' => hof_param('faction', array('kami', 'karavan')),
		'shard' => preg_match('/^[0-9]{1,10}$/D', $shard) ? $shard : '',
		'user_login' => hof_text_param('user_login'),
		'guild_name' => hof_text_param('guild_name'),
	);
}

// The figures that the service made from a template, or null
function hof_data($params, $name)
{
	global $USERS_DIR;

	if ($params['shard'] === '')
		return null;
	$json = @file_get_contents($USERS_DIR.'/'.$params['shard'].'/'.$name.'.json');
	$data = ($json === false) ? null : json_decode($json, true);
	return is_array($data) ? $data : null;
}

function hof_link($page, $params, $text)
{
	return '<a href="'.h($page.'?'.http_build_query($params, '', '&')).'">'.h($text).'</a>';
}

function hof_begin($title)
{
	header('Content-Type: text/html; charset=UTF-8');
	echo "<!DOCTYPE html>\n<html>\n<head><title>".h($title)."</title></head>\n<body bgcolor=\"#30353A\">\n";
}

function hof_end()
{
	echo "</body>\n</html>\n";
}

// A row of tabs. $tabs holds the label and the link of each; the active one is not a link.
function hof_tabs($tabs, $active, $heading, $width, $gap, $margin)
{
	$res = '<table valign="middle" width="825" align="center" cellspacing="20"><tr><td width="'.$margin.'"></td>';
	foreach ($tabs as $id => $tab)
	{
		$res .= '<td width="'.$width.'" bgcolor="#101112"><'.$heading.'><table border="8"><tr><td>'
			.($id === $active ? h($tab[0]) : $tab[1])
			.'</td></tr></table></'.$heading.'></td><td width="'.$gap.'"></td>';
	}
	return $res."</tr></table>\n";
}

// The tabs of the site and of the three rankings
function hof_page_tabs($texts, $params, $active, $ranking)
{
	$tabs = array('site' => array($texts['pages']['site'], hof_link('episode2_hof_chantier.php', $params, $texts['pages']['site'])));
	foreach (array('craft', 'harvest', 'fight') as $type)
	{
		$tabs[$type] = array($texts['pages'][$type],
			hof_link('episode2_hof_classement.php', $params + array('type' => $type, 'tableau' => $ranking), $texts['pages'][$type]));
	}
	return hof_tabs($tabs, $active, 'h1', 120, 7, 7);
}

function hof_progress_bar($percent, $height)
{
	$percent = max(0, min(100, (int)$percent));
	if ($percent == 0)
		return '<table width="200"><tr><td bgcolor="#281F1A" width="100%" height="'.$height.'" valign="middle" align="center">0%</td></tr></table>';

	if ($percent < 30)
		$color = '#9B1515';
	else if ($percent < 70)
		$color = '#A6AE25';
	else if ($percent < 100)
		$color = '#108E42';
	else
		$color = '#1442DA';
	return '<table width="200"><tr>'
		.'<td bgcolor="'.$color.'" width="'.$percent.'%" height="'.$height.'" valign="middle" align="center">'.$percent.'%</td>'
		.($percent < 100 ? '<td bgcolor="#281F1A"></td>' : '')
		.'</tr></table>';
}

// The best rows of a ranking, each name once, and behind them the row of the player or guild that
// reads the page when it is not among the best. $rows holds name, faction and score, best first.
function hof_best_rows($rows, $count, $own)
{
	$own = strtolower($own);
	// the client can write the shard behind the name of a player
	$ownShort = preg_replace('/\([^()]*\)$/D', '', $own);
	$found = array();
	$best = array();
	$ownFound = ($own === '');
	foreach ($rows as $row)
	{
		$place = count($found) + 1;
		if ($place > $count && $ownFound)
			break;
		$key = strtolower($row[0]);
		if (isset($found[$key]))
			continue;
		$found[$key] = true;
		$isOwn = (!$ownFound && ($key === $own || $key === $ownShort));
		if ($isOwn)
			$ownFound = true;
		if ($place <= $count || $isOwn)
			$best[$place] = array($row[0], $row[1], $row[2], $isOwn);
	}
	return $best;
}

function hof_score_table($texts, $params, $rows, $own)
{
	if ($params['faction'] === 'kami')
	{
		$colors = array('#1A807F', '#3E9D9C');
		$colorTitles = '#242E2E';
		$colorOwn = '#922121';
	}
	else
	{
		$colors = array('#922121', '#A04747');
		$colorTitles = '#322727';
		$colorOwn = '#1A807F';
	}

	$best = hof_best_rows($rows, 10, $own);
	if (!$best)
		return h($texts['nothing']);

	$vsep = '<td width="2" bgcolor="#101112"></td>';
	$hsep = '<tr bgcolor="#101112"><td height="2"></td><td></td><td></td><td></td><td></td><td></td><td></td></tr>'."\n";

	$res = '<table width="608" bgcolor="#101112" align="center"><tr><td height="8" width="5"></td><td width="600"></td><td width="5"></td></tr>'
		.'<tr><td></td><td align="center"><table bgcolor="'.$colors[0].'" width="591" border="0">'."\n"
		.'<tr align="center" valign="middle" bgcolor="'.$colorTitles.'">'
		.'<td width="85" height="20"><h5>'.h($texts['columns']['position']).'</h5></td>'.$vsep
		.'<td width="150"><h5>'.h($texts['columns']['name']).'</h5></td>'.$vsep
		.'<td width="150"><h5>'.h($texts['columns']['faction']).'</h5></td>'.$vsep
		.'<td width="200"><h5>'.h($texts['columns']['score']).'</h5></td></tr>'."\n";
	$previous = 0;
	foreach ($best as $place => $row)
	{
		$res .= $hsep;
		if ($place > $previous + 1)
		{
			$res .= '<tr bgcolor="'.$colorTitles.'" align="center" valign="middle"><td height="20">...</td>'.$vsep.'<td>...</td>'.$vsep.'<td>...</td>'.$vsep.'<td>...</td></tr>'."\n".$hsep;
		}
		$res .= '<tr bgcolor="'.($row[3] ? $colorOwn : $colors[$place % 2]).'" align="center" valign="middle">'
			.'<td height="20">'.$place.'</td>'.$vsep.'<td>'.h($row[0]).'</td>'.$vsep.'<td>'.h($row[1]).'</td>'.$vsep.'<td>'.(int)$row[2].'</td></tr>'."\n";
		$previous = $place;
	}
	return $res.'</table></td><td></td></tr><tr><td height="8" width="5"></td><td width="600"></td><td width="5"></td></tr></table>';
}
