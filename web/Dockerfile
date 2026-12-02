# syntax=docker/dockerfile:1.20
FROM serversideup/php:8.4-fpm-apache

# The client address is the address of the connection. The image's default
# (cloudflare) takes it from a request header for any private address, so a
# request from the host, the LAN or another container could choose its own
# address. TRUSTED_PROXY=cloudflare trusts that header from every private address
# again: use it only where the published port is reachable by Cloudflare alone.
ENV TRUSTED_PROXY=off

USER root
COPY apache/ryzomcore.conf /etc/apache2/conf-available/ryzomcore.conf
RUN a2enconf ryzomcore
COPY php-fpm/zzz-ryzomcore.conf /usr/local/etc/php-fpm.d/zzz-ryzomcore.conf

# The code belongs to root, so the web server, which runs as www-data, cannot
# alter the shipped code. www-data writes only where the site writes: new files
# in the web root and in private_php (the setup writes config.php,
# config_user.php, db_version_* and role_* in the web root; private_php gets the
# install key and the crash report log), which are root's directories open to
# the www-data group with the sticky bit, so the files of root there can be
# neither replaced nor removed; and the admin tool's compiled templates and
# graphs, and the login log.
COPY --parents docs private_php /var/www/html/
COPY public_php /var/www/html/public/
RUN chown root:root /var/www/html \
	&& chown root:www-data /var/www/html/public /var/www/html/private_php \
	&& chmod 1775 /var/www/html/public /var/www/html/private_php \
	&& chown www-data:www-data /var/www/html/public/admin/templates/default_c /var/www/html/public/admin/graphs_output \
	&& install -d -o www-data -g www-data -m 0700 /var/www/html/logs
USER www-data
