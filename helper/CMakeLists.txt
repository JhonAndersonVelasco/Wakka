install(PROGRAMS
    wakka_helper.py
    wakka-pty-runner
    wakka_deb2arch.py
    wakka_scheduled_runner.py
    wakka-helper
    wakka-helper-bg
    wakka-helper-upgrade
    wakka-helper-pacman
    wakka-pkexec-pacman
    DESTINATION lib/wakka
)

install(FILES org.javos.wakka.policy
    DESTINATION ${KDE_INSTALL_DATADIR}/polkit-1/actions
)

install(FILES 50-wakka.rules
    DESTINATION ${KDE_INSTALL_DATADIR}/polkit-1/rules.d
)
