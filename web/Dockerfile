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
USER www-data

COPY --chown=www-data:www-data --parents docs private_php /var/www/html/
COPY --chown=www-data:www-data public_php /var/www/html/public/
