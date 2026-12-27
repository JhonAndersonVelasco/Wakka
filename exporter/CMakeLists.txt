add_executable(wakka-exporter main.cpp WakkaExporter.cpp WakkaExporter.h)

target_link_libraries(wakka-exporter Wakka::Common KF6::CoreAddons KF6::I18n)
