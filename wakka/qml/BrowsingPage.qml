/*
 *   SPDX-FileCopyrightText: 2015 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
 *   SPDX-FileCopyrightText: 2021 Carl Schwan <carlschwan@kde.org>
 *
 *   SPDX-License-Identifier: LGPL-2.0-or-later
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.javos.wakka as Wakka
import org.javos.wakka.app as WakkaApp

WakkaPage {
    id: page

    title: prefs.t("home.title", prefs.rev, i18nc("@title:window the name of a top-level 'home' page", "Home"))
    objectName: "featured"

    actions: window.wideScreen ? [ searchAction ] : []

    header: WakkaInlineMessage {
        id: message

        inlineMessage: Wakka.ResourcesModel.inlineMessage ? Wakka.ResourcesModel.inlineMessage : app.homePageMessage
    }

    readonly property bool isHome: true

    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false

    WakkaApp.FeaturedModel {
        id: featuredModel
    }

    Kirigami.LoadingPlaceholder {
        visible: featuredModel.isFetching
        anchors.centerIn: parent
    }

    Loader {
        active: !featuredModel.isFetching && [featuredModel, popRep, recentlyUpdatedRepeater, gamesRep, devRep, archAppsRep].every((model) => model.count === 0)

        anchors.centerIn: parent
        width: parent.width - (Kirigami.Units.largeSpacing * 4)
        sourceComponent: Kirigami.PlaceholderMessage {
            readonly property Wakka.InlineMessage helpfulError: featuredModel.currentApplicationBackend?.explainDysfunction() ?? null

            icon.name: helpfulError?.iconName ?? ""
            text: prefs.t("home.unable_load", prefs.rev, i18n("Unable to load applications"))
            explanation: helpfulError?.message ?? ""

            helpfulAction: Kirigami.Action {
                icon.name: "applications-all"
                text: prefs.t("home.browse_all", prefs.rev, i18n("Browse All Applications"))
                onTriggered: Navigation.openCategory(Wakka.CategoryModel.findCategoryByName("All Applications"))
            }
        }
    }

    signal clearSearch()

    Kirigami.CardsLayout {
        id: apps

        maximumColumns: 4
        rowSpacing: page.padding
        columnSpacing: page.padding
        maximumColumnWidth: Kirigami.Units.gridUnit * 6

        Kirigami.Heading {
            id: popHeading
            // Need to undo some the row spacing of the parent layout which looks bad here
            Layout.bottomMargin: -(apps.rowSpacing / 2)
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("home.most_popular", prefs.rev, i18nc("@title:group", "Most Popular"))
            wrapMode: Text.Wrap
            visible: popRep.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: popRep
            model: WakkaApp.LimitedRowCountProxyModel {
                pageSize: apps.maximumColumns * 2
                sourceModel: WakkaApp.OdrsAppsModel {
                    // filter: FOSS
                }
            }
            delegate: GridApplicationDelegate {
                visible: !featuredModel.isFetching
                count: popRep.count
                columns: apps.columns
                maxUp: 0
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        QQC2.Button {
            text: prefs.t("home.see_more", prefs.rev, i18nc("@action:button", "See More"))
            icon.name: Qt.application.layoutDirection === Qt.LeftToRight ? "go-next-symbolic" : "go-next-rtl-symbolic"
            Layout.columnSpan: apps.columns
            // Nicer to have the arrow on the side it's pointing to
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.LeftToRight
            onClicked: Navigation.openCategory(Wakka.CategoryModel.findCategoryByName("All Applications"))
            visible: popRep.count > 0 && !featuredModel.isFetching
            Keys.onUpPressed: {
                var target = this
                for (var i = 0; i<popRep.numberItemsOnLastRow; i++) {
                    target = target.nextItemInFocusChain(false)
                }
                target.forceActiveFocus(Qt.TabFocusReason)
            }
            onFocusChanged: {
                if (focus) {
                    page.ensureVisible(this)
                }
            }
        }

        Kirigami.Heading {
            id: featuredHeading
            Layout.topMargin: page.padding
            // Need to undo some the row spacing of the parent layout which looks bad here
            Layout.bottomMargin: -(apps.rowSpacing / 2)
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("home.editors_choice", prefs.rev, i18nc("@title:group", "Editor’s Choice"))
            wrapMode: Text.Wrap
            visible: featuredRep.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: featuredRep
            model: featuredModel
            delegate: GridApplicationDelegate {
                numberItemsOnPreviousLastRow: ((popHeading.visible && popRep.numberItemsOnLastRow) || 0)
                count: featuredRep.count
                columns: apps.columns
                visible: !featuredModel.isFetching
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        Kirigami.Heading {
            id: recentlyUpdatedHeading
            Layout.topMargin: page.padding
            // Need to undo some the row spacing of the parent layout which looks bad here
            Layout.bottomMargin: -(apps.rowSpacing / 2)
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("home.recently_updated", prefs.rev, i18nc("@title:group", "Newly Published & Recently Updated"))
            wrapMode: Text.Wrap
            visible: recentlyUpdatedRepeater.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: recentlyUpdatedRepeater
            model: recentlyUpdatedModelInstantiator.object
            delegate: GridApplicationDelegate {
                numberItemsOnPreviousLastRow: ((featuredHeading.visible && featuredRep.numberItemsOnLastRow) ||
                                              (popHeading.visible && popRep.numberItemsOnLastRow) || 0)
                visible: !featuredModel.isFetching
                count: recentlyUpdatedRepeater.count
                columns: apps.columns
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        Kirigami.Heading {
            id: archAppsHeading
            Layout.topMargin: page.padding
            Layout.bottomMargin: -(apps.rowSpacing / 2)
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("installed.filter.apps", prefs.rev, i18n("Applications"))
            wrapMode: Text.Wrap
            visible: archAppsRep.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: archAppsRep
            model: WakkaApp.LimitedRowCountProxyModel {
                pageSize: apps.maximumColumns * 2
                sourceModel: Wakka.ResourcesProxyModel {
                    filteredCategoryName: "All Applications"
                    backendFilter: Wakka.ResourcesModel.currentApplicationBackend
                    typeFilter: Wakka.AbstractResource.Application
                    sortRole: Wakka.ResourcesProxyModel.NameRole
                    sortOrder: Qt.AscendingOrder
                }
            }
            delegate: GridApplicationDelegate {
                visible: !featuredModel.isFetching
                count: archAppsRep.count
                columns: apps.columns
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        Instantiator {
            id: recentlyUpdatedModelInstantiator

            active: {
                const backend = Wakka.ResourcesModel.currentApplicationBackend;
                if (!backend) {
                    return [];
                }
                // TODO: Add packagekit-backend of rolling distros
                return [
                    "arch-backend",
                    "flatpak-backend",
                    "snap-backend",
                ].includes(backend.name);
            }

            WakkaApp.LimitedRowCountProxyModel {
                pageSize: apps.maximumColumns * 2
                sourceModel: Wakka.ResourcesProxyModel {
                    filteredCategoryName: "All Applications"
                    backendFilter: Wakka.ResourcesModel.currentApplicationBackend
                    sortRole: Wakka.ResourcesProxyModel.ReleaseDateRole
                    sortOrder: Qt.DescendingOrder
                }
            }
        }

        Kirigami.Heading {
            id: gamesHeading
            Layout.topMargin: page.padding
            // Need to undo some the row spacing of the parent layout which looks bad here
            Layout.bottomMargin: -(apps.rowSpacing / 2)
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("home.highest_rated_games", prefs.rev, i18nc("@title:group", "Highest-Rated Games"))
            wrapMode: Text.Wrap
            visible: gamesRep.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: gamesRep
            model: WakkaApp.LimitedRowCountProxyModel {
                pageSize: apps.maximumColumns
                sourceModel: Wakka.ResourcesProxyModel {
                    filteredCategoryName: "Games"
                    backendFilter: Wakka.ResourcesModel.currentApplicationBackend
                    sortRole: Wakka.ResourcesProxyModel.SortableRatingRole
                    sortOrder: Qt.DescendingOrder
                }
            }
            delegate: GridApplicationDelegate {
                visible: !featuredModel.isFetching
                numberItemsOnPreviousLastRow: ((recentlyUpdatedHeading.visible && recentlyUpdatedRepeater.numberItemsOnLastRow ) ||
                                              (featuredHeading.visible && featuredRep.numberItemsOnLastRow) ||
                                              (popHeading.visible && popRep.numberItemsOnLastRow) || 0)
                count: gamesRep.count
                columns: apps.columns
                maxDown: 1
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        QQC2.Button {
            text: prefs.t("home.see_more", prefs.rev, i18nc("@action:button", "See More"))
            icon.name: Qt.application.layoutDirection === Qt.LeftToRight ? "go-next-symbolic" : "go-next-rtl-symbolic"
            Layout.columnSpan: apps.columns
            // Nicer to have the arrow on the side it's pointing to
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.LeftToRight
            onClicked: Navigation.openCategory(Wakka.CategoryModel.findCategoryByName("Games"))
            visible: gamesRep.count > 0 && !featuredModel.isFetching
            Keys.onUpPressed: {
                var target = this
                for (var i = 0; i<gamesRep.numberItemsOnLastRow; i++) {
                    target = target.nextItemInFocusChain(false)
                }
                target.forceActiveFocus(Qt.TabFocusReason)
            }
            Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            onFocusChanged: {
                if (focus) {
                    page.ensureVisible(this)
                }
            }
        }

        Kirigami.Heading {
            Layout.topMargin: page.padding
            Layout.columnSpan: apps.columns
            Layout.fillWidth: true
            text: prefs.t("home.highest_rated_dev", prefs.rev, i18nc("@title:group", "Highest-Rated Developer Tools"))
            wrapMode: Text.Wrap
            visible: devRep.count > 0 && !featuredModel.isFetching
        }

        Repeater {
            id: devRep
            model: WakkaApp.LimitedRowCountProxyModel {
                pageSize: apps.maximumColumns
                sourceModel: Wakka.ResourcesProxyModel {
                    filteredCategoryName: "Development"
                    backendFilter: Wakka.ResourcesModel.currentApplicationBackend
                    sortRole: Wakka.ResourcesProxyModel.SortableRatingRole
                    sortOrder: Qt.DescendingOrder
                }
            }
            delegate: GridApplicationDelegate {
                visible: !featuredModel.isFetching
                numberItemsOnPreviousLastRow: ((gamesHeading.visible && gamesRep.numberItemsOnLastRow) ||
                                              (recentlyUpdatedHeading.visible && recentlyUpdatedRepeater.numberItemsOnLastRow) ||
                                              (featuredHeading.visible && featuredRep.numberItemsOnLastRow) ||
                                              (popHeading.visible && popRep.numberItemsOnLastRow) || 0)
                count: devRep.count
                columns: apps.columns
                maxUp: 1
                maxDown: 1
            }
            property int numberItemsOnLastRow: (count % apps.columns) || apps.columns
        }

        QQC2.Button {
            text: prefs.t("home.see_more", prefs.rev, i18nc("@action:button", "See More"))
            icon.name: Qt.application.layoutDirection === Qt.LeftToRight ? "go-next-symbolic" : "go-next-rtl-symbolic"
            Layout.columnSpan: apps.columns
            // Nicer to have the arrow on the side it's pointing to
            LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.LeftToRight
            onClicked: Navigation.openCategory(Wakka.CategoryModel.findCategoryByName("Development"))
            visible: devRep.count > 0 && !featuredModel.isFetching
            Keys.onUpPressed: {
                var target = this
                for (var i = 0; i<devRep.numberItemsOnLastRow; i++) {
                    target = target.nextItemInFocusChain(false)
                }
                target.forceActiveFocus(Qt.TabFocusReason)
            }
            onFocusChanged: {
                if (focus) {
                    page.ensureVisible(this)
                }
            }
        }
    }
}
