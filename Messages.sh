#! /usr/bin/env bash

$EXTRACTRC --context="Category" --tag-group=none --tag=Name `find libwakka -name "*-categories.xml"` >> rc.cpp
$XGETTEXT rc.cpp `find libwakka -name \*.cpp -o -name \*.qml` -o $podir/libwakka.pot
$XGETTEXT `find wakka -name \*.cpp -o -name \*.qml -o -name \*.js` -o $podir/wakka.pot
$XGETTEXT `find kcm -name \*.cpp -o -name \*.qml` -o $podir/kcm_updates.pot
