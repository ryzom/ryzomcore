<?php

// Account Management Tool - Interface language
//
// The language is one of accountLanguages(). It is chosen, in this order, by
//   1. ?lang=xx            (also stored in the cookie account_lang for a year)
//   2. the cookie account_lang
//   3. the Accept-Language header of the browser (first supported language)
//   4. en
// The texts are in lang/<code>.php, each file returns array(key => text).
// English is the fallback for a key a language does not have yet.
//
// t($key, array('name' => value))  plain text, {name} is replaced
// th(...)    the same, escaped for HTML (template and values)
// thh(...)   the template is escaped, the values are inserted as they are
//            (the caller escapes them: for a value like <strong>..</strong>)
// tn($key, $n, $params)  plural: uses $key.one/.few/.many/.other and {n}
// The caller escapes t() and tn() output with h() when it prints it.

// run through index.php only: opened directly, a page stops here
if (!defined('NEL_ACCOUNT_TOOL'))
	exit;

/** The languages of the tool: code => name in that language */
function accountLanguages()
{
	return array(
		'en' => 'English',
		'fr' => 'Fran&ccedil;ais',
		'de' => 'Deutsch',
		'es' => 'Espa&ntilde;ol',
		'ru' => '&#1056;&#1091;&#1089;&#1089;&#1082;&#1080;&#1081;',
	);
}

/** True when the cookie of this request is sent over tls */
function accountRequestIsHttps()
{
	return (isset($_SERVER['HTTPS']) && $_SERVER['HTTPS'] !== '' && strtolower($_SERVER['HTTPS']) !== 'off')
		|| (isset($_SERVER['SERVER_PORT']) && (int)$_SERVER['SERVER_PORT'] === 443);
}

/** The first supported language of the Accept-Language header, or '' */
function accountLanguageFromHeader($header)
{
	$found = array();
	$pos = 0;
	foreach (explode(',', substr((string)$header, 0, 512)) as $part) {
		$bits = explode(';', trim($part));
		$tag = strtolower(trim($bits[0]));
		$q = 1.0;
		for ($i = 1; $i < count($bits); ++$i) {
			if (preg_match('/^\s*q\s*=\s*([0-9.]+)\s*$/i', $bits[$i], $m)) {
				$q = (float)$m[1];
			}
		}
		if (preg_match('/^([a-z]{2})(-[a-z0-9-]+)?$/', $tag, $m) && $q > 0) {
			$found[] = array($q, $pos++, $m[1]);
		}
	}
	// highest q first, the header order among equal ones
	usort($found, function ($a, $b) {
		if ($a[0] != $b[0]) {
			return $a[0] < $b[0] ? 1 : -1;
		}
		return $a[1] - $b[1];
	});
	$languages = accountLanguages();
	foreach ($found as $f) {
		if (isset($languages[$f[2]])) {
			return $f[2];
		}
	}
	return '';
}

/** Choose the language of this request and remember an explicit choice */
function accountLanguageInit()
{
	global $accountLang;
	$languages = accountLanguages();
	$accountLang = 'en';
	if (isset($_GET['lang']) && is_string($_GET['lang']) && isset($languages[$_GET['lang']])
		&& preg_match('/^[a-z]{2}$/', $_GET['lang'])) {
		$accountLang = $_GET['lang'];
		if (!headers_sent()) {
			$path = rtrim(str_replace('\\', '/', dirname(isset($_SERVER['SCRIPT_NAME']) ? $_SERVER['SCRIPT_NAME'] : '/')), '/') . '/';
			if (!preg_match('#^/[A-Za-z0-9._~/-]*$#', $path)) {
				$path = '/';
			}
			setcookie('account_lang', $accountLang, array(
				'expires' => time() + 365 * 86400,
				'path' => $path,
				'secure' => accountRequestIsHttps(),
				'httponly' => true,
				'samesite' => 'Lax',
			));
		}
	} elseif (isset($_COOKIE['account_lang']) && is_string($_COOKIE['account_lang'])
		&& isset($languages[$_COOKIE['account_lang']]) && preg_match('/^[a-z]{2}$/', $_COOKIE['account_lang'])) {
		$accountLang = $_COOKIE['account_lang'];
	} else {
		$fromHeader = accountLanguageFromHeader(isset($_SERVER['HTTP_ACCEPT_LANGUAGE']) ? $_SERVER['HTTP_ACCEPT_LANGUAGE'] : '');
		if ($fromHeader !== '') {
			$accountLang = $fromHeader;
		}
	}
	// the page depends on the cookie and the header
	header('Vary: Cookie, Accept-Language', false);
	return $accountLang;
}

/** The code of the language of this request */
function accountLang()
{
	global $accountLang;
	return isset($accountLang) ? $accountLang : 'en';
}

/** The text table of a language (loaded once) */
function accountLangTable($code)
{
	static $tables = array();
	if (!isset($tables[$code])) {
		$file = dirname(__FILE__) . '/lang/' . $code . '.php';
		$tables[$code] = (preg_match('/^[a-z]{2}$/', $code) && is_file($file)) ? (array)include($file) : array();
	}
	return $tables[$code];
}

/** The text of a key in the current language, else English, else null */
function accountLangLookup($key)
{
	$table = accountLangTable(accountLang());
	if (isset($table[$key])) {
		return $table[$key];
	}
	$en = accountLangTable('en');
	return isset($en[$key]) ? $en[$key] : null;
}

/** Replace {name} in a text with the values */
function accountLangFill($text, $params)
{
	if (!$params) {
		return $text;
	}
	$map = array();
	foreach ($params as $name => $value) {
		$map['{' . $name . '}'] = (string)$value;
	}
	return strtr($text, $map);
}

/** Plain text of a key; a key nobody wrote shows up as [key] */
function t($key, $params = array())
{
	$text = accountLangLookup($key);
	if ($text === null) {
		error_log('account tool: missing translation key ' . $key);
		return '[' . $key . ']';
	}
	return accountLangFill($text, $params);
}

/** The text of a key, or $default when there is none */
function tx($key, $default)
{
	$text = accountLangLookup($key);
	return $text === null ? $default : $text;
}

/** HTML: the translated text and the values, all escaped */
function th($key, $params = array())
{
	$escaped = array();
	foreach ($params as $name => $value) {
		$escaped[$name] = h($value);
	}
	return thh($key, $escaped);
}

/** HTML: the translated text escaped, the values inserted as they are */
function thh($key, $params = array())
{
	$text = accountLangLookup($key);
	if ($text === null) {
		error_log('account tool: missing translation key ' . $key);
		return h('[' . $key . ']');
	}
	return accountLangFill(h($text), $params);
}

/** The plural form of a number in a language: one, few, many or other */
function accountPluralForm($code, $n)
{
	$n = abs((int)$n);
	if ($code === 'ru') {
		if ($n % 10 === 1 && $n % 100 !== 11) {
			return 'one';
		}
		if ($n % 10 >= 2 && $n % 10 <= 4 && ($n % 100 < 12 || $n % 100 > 14)) {
			return 'few';
		}
		return 'many';
	}
	if ($code === 'fr') {
		return $n < 2 ? 'one' : 'other';
	}
	return $n === 1 ? 'one' : 'other';
}

/** Plain text with a count: $key.one/.few/.many/.other, {n} is the count */
function tn($key, $n, $params = array())
{
	$form = accountPluralForm(accountLang(), $n);
	$text = accountLangLookup($key . '.' . $form);
	if ($text === null) {
		$text = accountLangLookup($key . '.other');
	}
	if ($text === null) {
		$text = accountLangLookup($key . '.one');
	}
	if ($text === null) {
		error_log('account tool: missing translation key ' . $key);
		return '[' . $key . ']';
	}
	$params['n'] = (int)$n;
	return accountLangFill($text, $params);
}

/**
 * A message of the shared account code (tools/account_common.php, also used
 * by the setup) in the current language. Those messages are English text; an
 * unknown one is returned as it is.
 */
function accountMessage($message)
{
	static $exact = array(
		'Please enter a valid email address.' => 'val.email_invalid',
		'This email address cannot be used.' => 'val.email_unusable',
		'All fields are required.' => 'val.all_required',
		'Username may only contain letters, numbers, and underscores.' => 'val.username_chars',
		'Passwords do not match.' => 'val.password_mismatch',
		'This username is already taken.' => 'val.username_taken',
		'This email is already registered.' => 'val.email_taken',
	);
	if (isset($exact[$message])) {
		return t($exact[$message]);
	}
	if (preg_match('/^Username must be between (\d+) and (\d+) characters\.$/', $message, $m)) {
		return t('val.username_length', array('min' => $m[1], 'max' => $m[2]));
	}
	if (preg_match('/^Password must be between (\d+) and (\d+) characters\.$/', $message, $m)) {
		return t('val.password_length', array('min' => $m[1], 'max' => $m[2]));
	}
	return $message;
}

/** The language switcher: links to the same page with ?lang=xx */
function accountLanguageSwitcher($currentPage)
{
	$page = preg_match('/^[a-z_]+$/', (string)$currentPage) ? $currentPage : 'home';
	// the invite of the registration page stays when the language changes
	$keep = '';
	if ($page === 'register') {
		$invite = isset($_POST['invite']) ? $_POST['invite'] : (isset($_GET['invite']) ? $_GET['invite'] : '');
		if (preg_match('/^[0-9a-f]{64}$/D', $invite)) {
			$keep = '&amp;invite=' . $invite;
		}
	}
	$out = '<ul class="langs" id="langs" aria-label="' . h(t('nav.language')) . '">';
	foreach (accountLanguages() as $code => $name) {
		$cls = ($code === accountLang()) ? ' class="active" aria-current="true"' : '';
		$out .= '<li><a' . $cls . ' lang="' . $code . '" hreflang="' . $code . '" href="index.php?page=' . $page . $keep . '&amp;lang=' . $code . '">' . $name . '</a></li>';
	}
	return $out . '</ul>';
}

/* end of file */
