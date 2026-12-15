check_PROGRAMS = test_logic test_screen test_properties test_paths test_faults test_i18n
TESTS = $(check_PROGRAMS) test_cli.sh
AM_CPPFLAGS = -I$(top_srcdir)/src/include -I$(top_builddir) $(LIBIZUMI_CPPFLAGS) $(CURSES_CFLAGS)
LDADD = $(top_builddir)/src/libizumi_tui.la $(CURSES_LIBS)
if SYSTEM_LIBIZUMI
LDADD += -lizumi
AM_LDFLAGS = $(LIBIZUMI_LDFLAGS)
else
LDADD += $(LIBIZUMI_LA)
endif
test_paths_LDFLAGS = $(AM_LDFLAGS) -Wl,--wrap=getpwnam
test_faults_LDFLAGS = $(AM_LDFLAGS) -Wl,--wrap=malloc -Wl,--wrap=realloc -Wl,--wrap=strdup -Wl,--wrap=read \
    -Wl,--wrap=fdopen -Wl,--wrap=fputs -Wl,--wrap=calloc -Wl,--wrap=fprintf -Wl,--wrap=fwrite -Wl,--wrap=flock
EXTRA_DIST = test.h test_cli.sh test_cli.py check_coverage.py \
    test_active_cli.py test_alignment_cli.py test_clip_cli.py test_copy_cli.py \
    test_details_cli.py test_divergence_cli.py test_filter_cli.py test_flush_cli.py \
    test_gzip_cli.py test_help_cli.py test_highlights_cli.py test_horizontal_cli.py \
    test_panel_cli.py test_recent_cli.py test_sources_cli.py
TESTS_ENVIRONMENT = IZUMI_BINARY='$(abs_top_builddir)/src/izumi' PYTHON3='$(PYTHON3)'
MOSTLYCLEANFILES = *.gcda *.gcno *.gcov

# test_i18n reads the catalogs compiled in po/ from a locale tree laid out
# like the installed one.
test_i18n_CPPFLAGS = $(AM_CPPFLAGS) -DTEST_LOCALEDIR='"$(abs_builddir)/locale"'

if BUILD_MO
check_DATA = locale/ca/LC_MESSAGES/$(PACKAGE).mo locale/es/LC_MESSAGES/$(PACKAGE).mo

locale/ca/LC_MESSAGES/$(PACKAGE).mo: $(top_builddir)/po/ca.mo
	$(AM_V_GEN)$(MKDIR_P) locale/ca/LC_MESSAGES && cp $(top_builddir)/po/ca.mo $@

locale/es/LC_MESSAGES/$(PACKAGE).mo: $(top_builddir)/po/es.mo
	$(AM_V_GEN)$(MKDIR_P) locale/es/LC_MESSAGES && cp $(top_builddir)/po/es.mo $@
endif

clean-local:
	rm -rf locale
