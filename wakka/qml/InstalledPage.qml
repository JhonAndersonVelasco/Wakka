import org.kde.kirigami as Kirigami
import org.javos.wakka as Wakka
import org.javos.wakka.app as WakkaApp

ApplicationsListPage {
    id: page

    stateFilter: Wakka.AbstractResource.Installed
    allBackends: true
    sortProperty: "installedPageSorting"
    sortRole: WakkaApp.WakkaSettings.installedPageSorting

    name: prefs.t("installed.title", prefs.rev, i18n("Installed"))
    showRating: false
    showSize: true
    showRollbackButton: true
    canNavigate: false
    canCategorize: true
    leadingActions: [filterAction]

    property string selectedFilterKey: "all"

    function selectedFilterLabel() {
        if (selectedFilterKey === "apps") return prefs.t("installed.filter.apps", prefs.rev, i18n("Applications"))
        if (selectedFilterKey === "system") return prefs.t("installed.filter.system", prefs.rev, i18n("System / Libraries"))
        if (selectedFilterKey === "addons") return prefs.t("installed.filter.addons", prefs.rev, i18n("Add-ons"))
        if (selectedFilterKey === "aur") return prefs.t("installed.filter.aur", prefs.rev, i18n("AUR"))
        if (selectedFilterKey === "local") return prefs.t("installed.filter.local", prefs.rev, i18n("AppImage / Local"))
        return prefs.t("installed.filter.all", prefs.rev, i18n("All"))
    }

    function applyFilter(key) {
        selectedFilterKey = key
        if (key === "all") {
            typeFilter = -1
            originFilter = ""
        } else if (key === "apps") {
            typeFilter = Wakka.AbstractResource.Application
            originFilter = ""
        } else if (key === "system") {
            typeFilter = Wakka.AbstractResource.System
            originFilter = ""
        } else if (key === "addons") {
            typeFilter = Wakka.AbstractResource.Addon
            originFilter = ""
        } else if (key === "aur") {
            typeFilter = -1
            originFilter = "AUR"
        } else if (key === "local") {
            typeFilter = -1
            originFilter = "AppImage"
        }
    }

    Kirigami.Action {
        id: filterAction
        text: prefs.t("installed.filter.label", prefs.rev, i18n("Filter: %1", page.selectedFilterLabel())).replace("%1", page.selectedFilterLabel())
        icon.name: "view-filter"
        Kirigami.Action {
            text: prefs.t("installed.filter.all", prefs.rev, i18n("All"))
            checkable: true
            checked: page.selectedFilterKey === "all"
            onTriggered: page.applyFilter("all")
        }
        Kirigami.Action {
            text: prefs.t("installed.filter.apps", prefs.rev, i18n("Applications"))
            checkable: true
            checked: page.selectedFilterKey === "apps"
            onTriggered: page.applyFilter("apps")
        }
        Kirigami.Action {
            text: prefs.t("installed.filter.system", prefs.rev, i18n("System / Libraries"))
            checkable: true
            checked: page.selectedFilterKey === "system"
            onTriggered: page.applyFilter("system")
        }
        Kirigami.Action {
            text: prefs.t("installed.filter.addons", prefs.rev, i18n("Add-ons"))
            checkable: true
            checked: page.selectedFilterKey === "addons"
            onTriggered: page.applyFilter("addons")
        }
        Kirigami.Action {
            text: prefs.t("installed.filter.aur", prefs.rev, i18n("AUR"))
            checkable: true
            checked: page.selectedFilterKey === "aur"
            onTriggered: page.applyFilter("aur")
        }
        Kirigami.Action {
            text: prefs.t("installed.filter.local", prefs.rev, i18n("AppImage / Local"))
            checkable: true
            checked: page.selectedFilterKey === "local"
            onTriggered: page.applyFilter("local")
        }
    }
}
