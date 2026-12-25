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

// The texts of the halls of fame of Episode 2, in French. The words in braces are filled in by
// hof_lib.php: {workers} and {work} from 'workers', {CITY}, {of_city} and {in_city} from
// 'cities', {ISLAND}, {island} and {act} from 'acts'.

return array(
	'title' => 'Stèle de valeur - Episode II : Les demeures des dieux',
	'nothing' => 'Rien n\'a encore été consigné ici.',
	'pages' => array(
		'site' => 'CHANTIER',
		'craft' => 'ARTISANAT',
		'harvest' => 'RECOLTE',
		'fight' => 'COMBAT',
	),
	'rankings' => array(
		'total' => 'TOTAL',
		'faction' => 'FACTION',
		'site' => 'CHANTIER',
		'act' => 'ACTE',
	),
	'columns' => array(
		'position' => 'POSITION',
		'name' => 'NOM',
		'faction' => 'FACTION',
		'score' => 'SCORE',
	),
	'heading' => array(
		'craft' => 'CLASSEMENT ARTISANAT',
		'harvest' => 'CLASSEMENT RECOLTE',
		'fight' => 'CLASSEMENT COMBAT',
	),
	'players' => array(
		'craft' => 'CLASSEMENT DES ARTISANTS',
		'harvest' => 'CLASSEMENT DES RECOLTEURS',
		'fight' => 'CLASSEMENT DES COMBATTANTS',
	),
	'guilds' => 'CLASSEMENT DES GUILDES',
	'sites' => array(
		'kami' => array(
			'progress' => 'Construction du Sanctuaire :',
			'parts' => array(
				'Racine :',
				'Tronc :',
				'Fibres :',
				'Ecorce :',
				'Feuille :',
				'Fleur :',
				'Symbole :',
				'Noyau :',
			),
			'names' => array(
				'fyros' => 'Sanctuaire Kamiste de Pyr',
				'matis' => 'Sanctuaire Kamiste d\'Yrkanis',
				'tryker' => 'Sanctuaire Kamiste de Fairhaven',
				'zorai' => 'Sanctuaire Kamiste de Zora',
			),
		),
		'karavan' => array(
			'progress' => 'Construction du temple :',
			'parts' => array(
				'Socle :',
				'Colonne :',
				'Combles :',
				'Murailles :',
				'Revêtement :',
				'Ornement :',
				'Statue :',
				'Colonne de Justice :',
			),
			'names' => array(
				'fyros' => 'Temple Karavanier de Pyr',
				'matis' => 'Temple Karavanier d\'Yrkanis',
				'tryker' => 'Temple Karavanier de Fairhaven',
				'zorai' => 'Temple Karavanier de Zora',
			),
		),
	),
	'workers' => array(
		'craft' => array(
			'{workers}' => 'artisans',
			'{work}' => 'd\'artisans',
		),
		'harvest' => array(
			'{workers}' => 'recolteurs',
			'{work}' => 'de recolteurs',
		),
		'fight' => array(
			'{workers}' => 'combattants',
			'{work}' => 'de combattants',
		),
	),
	'cities' => array(
		'fyros' => array(
			'{CITY}' => 'DE PYR',
			'{of_city}' => 'de Pyr',
			'{in_city}' => 'à Pyr',
		),
		'matis' => array(
			'{CITY}' => 'D\'YRKANIS',
			'{of_city}' => 'd\'Yrkanis',
			'{in_city}' => 'à Yrkanis',
		),
		'tryker' => array(
			'{CITY}' => 'DE FAIRHAVEN',
			'{of_city}' => 'de Fairhaven',
			'{in_city}' => 'à Fairhaven',
		),
		'zorai' => array(
			'{CITY}' => 'DE ZORA',
			'{of_city}' => 'de Zora',
			'{in_city}' => 'à Zora',
		),
	),
	'acts' => array(
		1 => array(
			'{ISLAND}' => 'LES DUNES D\'AELIUS',
			'{island}' => 'les dunes d\'Aelius',
			'{act}' => 'I',
		),
		2 => array(
			'{ISLAND}' => 'LE LAC D\'OLKERN',
			'{island}' => 'le lac d\'Olkern',
			'{act}' => 'II',
		),
		3 => array(
			'{ISLAND}' => 'LE BOIS D\'ALMATI',
			'{island}' => 'le bois d\'Almati',
			'{act}' => 'III',
		),
	),
	'ranking_texts' => array(
		'total' => array(
			'kami' => array(
				'title' => 'LES DEMEURES DES DIEUX',
				'players' => 'Les grands {workers}',
				'players_text' => 'Classement des dix meilleurs {workers} d\'Atys ayant participé à la construction des monuments des dieux.',
				'guilds' => 'Les grandes guilde {work}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} d\'Atys ayant participé à la construction des monuments des dieux.',
			),
			'karavan' => array(
				'title' => 'LES DEMEURES DES DIEUX',
				'players' => 'Les grands {workers}',
				'players_text' => 'Classement des dix meilleurs {workers} d\'Atys ayant participé à la construction des monuments des dieux.',
				'guilds' => 'Les grandes guilde {work}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} d\'Atys ayant participé à la construction des monuments des dieux.',
			),
		),
		'faction' => array(
			'kami' => array(
				'title' => 'LES DEMEURES DES DIEUX',
				'players' => 'Les grands {workers} de Ma-Duk',
				'players_text' => 'Classement des dix meilleurs {workers} kamistes ayant participé à la construction des sanctuaires de Ma-Duk.',
				'guilds' => 'Les grandes guildes {work} de Ma-Duk',
				'guilds_text' => 'Classement des dix meilleures guildes {work} kamistes ayant participé à la construction des sanctuaires de Ma-Duk.',
			),
			'karavan' => array(
				'title' => 'LES DEMEURES DES DIEUX',
				'players' => 'Les grands {workers} de Jena',
				'players_text' => 'Classement des dix meilleurs {workers} karavaniers ayant participé à la construction des temples de Jena.',
				'guilds' => 'Les grandes guildes {work} de Jena',
				'guilds_text' => 'Classement des dix meilleures guildes {work} karavaniers ayant participé à la construction des temples de Jena.',
			),
		),
		'site' => array(
			'kami' => array(
				'title' => 'LE SANCTUAIRE KAMISTE {CITY}',
				'players' => 'Les grands {workers} kamistes {of_city}',
				'players_text' => 'Classement des dix meilleurs {workers} kamistes ayant participé à la construction du sanctuaire de Ma-Duk {in_city}.',
				'guilds' => 'Les grandes guildes {work} kamistes {of_city}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} kamistes ayant participé à la construction du sanctuaire de Ma-Duk {in_city}.',
			),
			'karavan' => array(
				'title' => 'LE TEMPLE KARAVANIER {CITY}',
				'players' => 'Les grands {workers} karavaniers {of_city}',
				'players_text' => 'Classement des dix meilleurs {workers} karavaniers ayant participé à la construction du temple de Jena {in_city}.',
				'guilds' => 'Les grandes guildes {work} karavaniers {of_city}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} karavaniers ayant participé à la construction du temple de Jena {in_city}.',
			),
		),
		'act' => array(
			'kami' => array(
				'title' => '{ISLAND}',
				'players' => 'Les grands {workers} kamistes {of_city} ayant travaillé dans {island}',
				'players_text' => 'Classement des dix meilleurs {workers} kamistes ayant participé à la construction du sanctuaire de Ma-Duk {in_city} pendant l\'Acte {act}.',
				'guilds' => 'Les grandes guildes {work} kamistes {in_city} ayant travaillé dans {island}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} kamistes ayant participé à la construction du sanctuaire de Ma-Duk {in_city} pendant l\'Acte {act}.',
			),
			'karavan' => array(
				'title' => '{ISLAND}',
				'players' => 'Les grands {workers} karavaniers {of_city} ayant travaillé dans {island}',
				'players_text' => 'Classement des dix meilleurs {workers} karavaniers ayant participé à la construction du sanctuaire de Ma-Duk {in_city} pendant l\'Acte {act}.',
				'guilds' => 'Les grandes guildes {work} karavaniers {in_city} ayant travaillé dans {island}',
				'guilds_text' => 'Classement des dix meilleures guildes {work} karavaniers ayant participé à la construction du temple de Jena {in_city} pendant l\'Acte {act}.',
			),
		),
	),
);
