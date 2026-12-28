.PHONY: test nds apk desktop tls-lab localsend localsend-test
test: tests/localsend_http_host tests/localsend_sender_host tests/localsend_image_host tests/localsend_touch_host tests/localsend_ui_host
	./tests/localsend_touch_host
	ASAN_OPTIONS=detect_leaks=0 ./tests/localsend_ui_host
	sh tests/test_localsend_inbox.sh
	sh tests/test_localsend_json.sh
	cc -DHOST_TEST -Wno-deprecated-declarations -Wall -Wextra -Wno-unused-parameter -fsanitize=undefined tests/native.c dsi/source/probe.c -Wl,--wrap=statvfs -lcrypto -o tests/native
	python3 tests/check.py
	sh tests/test_staged_storage.sh
	cc -DHOST_TEST -std=c11 -Wno-deprecated-declarations -Wall -Wextra -Werror -fsanitize=undefined tests/secure_native.c tests/storage_posix.c dsi/source/staged_storage.c -lssl -lcrypto -o tests/secure_native
	python3 -m unittest discover -s tests -v
nds:
	$(MAKE) -C dsi
desktop:
	python3 -c "import zipapp; zipapp.create_archive('desktop','DSiLink.pyz',main='dsilink:entry',compressed=True,filter=lambda p:p.suffix=='.py')"
apk:
	cd android && ./gradlew assembleDebug
	cp android/build/outputs/apk/debug/*-debug.apk DSiLink-Android.apk
tls-lab:
	$(MAKE) -C dsi_tls_lab
	python3 -c "import zipapp; zipapp.create_archive('desktop','DSiLink-TLS-Lab.pyz',main='tls_lan_lab:main',compressed=True,filter=lambda p:p.suffix=='.py')"

localsend:
	$(MAKE) -C dsi_localsend
localsend-test: tests/localsend_http_host tests/localsend_sender_host tests/localsend_image_host tests/localsend_touch_host tests/localsend_ui_host
	./tests/localsend_touch_host
	ASAN_OPTIONS=detect_leaks=0 ./tests/localsend_ui_host
	sh tests/test_localsend_inbox.sh
	sh tests/test_localsend_json.sh
	python3 -m unittest discover -s tests -p 'test_localsend_*.py' -v
tests/localsend_http_host: tests/localsend_http_host.c $(wildcard dsi_localsend/source/ls_*.c dsi_localsend/source/*.h) dsi_localsend/source/inbox.c
	$(CC) -DHOST_TEST -std=c11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fsanitize=undefined tests/localsend_http_host.c dsi_localsend/source/ls_server.c dsi_localsend/source/ls_json.c dsi_localsend/source/inbox.c -lcrypto -o $@

tests/localsend_sender_host: tests/localsend_sender_host.c dsi_localsend/source/ls_client.c dsi_localsend/source/ls_catalog.c dsi_localsend/source/ls_json.c dsi_localsend/source/inbox.c $(wildcard dsi_localsend/source/*.h)
	$(CC) -DHOST_TEST -std=c11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fsanitize=undefined tests/localsend_sender_host.c dsi_localsend/source/ls_client.c dsi_localsend/source/ls_catalog.c dsi_localsend/source/ls_json.c dsi_localsend/source/inbox.c -lcrypto -o $@

tests/localsend_image_host: tests/localsend_image_host.c $(wildcard dsi_localsend/source/ls_image.* dsi_localsend/source/ls_gallery.* dsi_localsend/source/ls_gallery_ui.* dsi_localsend/source/ls_ui.* dsi_localsend/source/ls_catalog.* dsi_localsend/source/vendor/*) dsi_localsend/source/inbox.c
	$(CC) -DHOST_TEST -std=c11 -Wall -Wextra -Werror -Wno-deprecated-declarations -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g -no-pie -fwrapv tests/localsend_image_host.c dsi_localsend/source/ls_image.c dsi_localsend/source/ls_gallery.c dsi_localsend/source/ls_gallery_ui.c dsi_localsend/source/ls_ui.c dsi_localsend/source/ls_catalog.c dsi_localsend/source/inbox.c dsi_localsend/source/vendor/lodepng.c dsi_localsend/source/vendor/tjpgd.c -lcrypto -o $@

tests/localsend_touch_host: tests/localsend_touch_host.c dsi_localsend/source/ls_touch.h
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=undefined $< -o $@

tests/localsend_ui_host: tests/localsend_ui_host.c dsi_localsend/source/ls_ui.c dsi_localsend/source/ls_ui.h
	$(CC) -std=c11 -Wall -Wextra -Werror -DHOST_TEST -fsanitize=address,undefined -fno-sanitize-recover=all -g -no-pie tests/localsend_ui_host.c dsi_localsend/source/ls_ui.c -o $@
