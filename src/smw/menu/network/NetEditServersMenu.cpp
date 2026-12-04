#include "NetEditServersMenu.h"

#include "ResourceManager.h"
#include "net.h"
#include "ui/MI_Button.h"
#include "ui/MI_Image.h"
#include "ui/MI_StringScroll.h"
#include "ui/MI_Text.h"
#include "ui/MI_TextField.h"

#include <cassert>
#include <cstring>

extern CResourceManager* rm;


UI_NetEditServersMenu::UI_NetEditServersMenu()
    : UI_Menu()
{
    currentState = DEFAULT;
    dialogTextData.clear();

    miBackButton = new MI_Button(&rm->spr_selectfield, 544, 432, "Back", 80, TextAlign::CENTER);
    miBackButton->SetCode(MENU_CODE_TO_NET_SERVERS_MENU);

    miAddButton = new MI_Button(&rm->spr_selectfield, 40, 40, "Add", 200, TextAlign::CENTER);
    miAddButton->SetCode(MENU_CODE_NET_ADDREMOVE_SERVER_ON_ADD_BTN);

    miEditButton = new MI_Button(&rm->spr_selectfield, 40, 80, "Edit", 200, TextAlign::CENTER);
    miEditButton->SetCode(MENU_CODE_NET_ADDREMOVE_SERVER_ON_EDIT_BTN);

    miRemoveButton = new MI_Button(&rm->spr_selectfield, 40, 120, "Remove", 200, TextAlign::CENTER);
    miRemoveButton->SetCode(MENU_CODE_NET_ADDREMOVE_SERVER_ON_DELETE_BTN);

    miInstructionsText1 = new MI_Text("", 40, 195, 0, true, TextAlign::LEFT);
    miInstructionsText2 = new MI_Text("", 40, 215, 0, true, TextAlign::LEFT);

    miLeftHeaderBar = new MI_Image(&rm->menu_plain_field, 0, 0, 0, 0, 320, 32, 1, 1, 0);
    miRightHeaderBar = new MI_Image(&rm->menu_plain_field, 320, 0, 192, 0, 320, 32, 1, 1, 0);
    miHeaderText = new MI_HeaderText("Add/Remove Servers Menu", 320, 5);

    miServerScroll = new MI_StringScroll(&rm->menu_plain_field, 260, 32, 350, 9);
    miServerScroll->SetAutoModify(true);
    miServerScroll->SetAcceptCode(MENU_CODE_NET_ADDREMOVE_SERVER_ON_SELECT);
    miServerScroll->SetCancelCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);
    miServerScroll->Deactivate();

    miDialogTitle = new MI_Text("Enter a new server address below:", 40, 370, 0, true, TextAlign::LEFT);
    miDialogTextField = new MI_TextField(&rm->menu_plain_field, 40, 395, "URL or IP", 640 - 2 * 40, 150);
    miDialogTextField->SetData(dialogTextData, 127);
    miDialogOK = new MI_Button(&rm->spr_selectfield, 40, 432, "OK", 100, TextAlign::CENTER);
    miDialogOK->SetCode(MENU_CODE_NET_ADDREMOVE_SERVER_ON_DIALOG_OK_BTN);
    miDialogCancel = new MI_Button(&rm->spr_selectfield, 150, 432, "Cancel", 100, TextAlign::CENTER);
    miDialogCancel->SetCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);

    miDialogTitle->setVisible(false);
    miDialogTextField->setVisible(false);
    miDialogOK->setVisible(false);
    miDialogCancel->setVisible(false);

    AddControl(miAddButton, miBackButton, miEditButton, NULL, NULL);
    AddControl(miEditButton, miAddButton, miRemoveButton, NULL, NULL);
    AddControl(miRemoveButton, miEditButton, miBackButton, NULL, NULL);
    AddControl(miBackButton, miRemoveButton, miAddButton, NULL, NULL);

    AddNonControl(miLeftHeaderBar);
    AddNonControl(miRightHeaderBar);
    AddNonControl(miHeaderText);
    AddNonControl(miInstructionsText1);
    AddNonControl(miInstructionsText2);

    AddControl(miServerScroll, NULL, NULL, NULL, NULL);

    AddNonControl(miDialogTitle);
    AddControl(miDialogTextField, miDialogOK, miDialogOK, NULL, NULL);
    AddControl(miDialogOK, miDialogTextField, miDialogTextField, miDialogCancel, miDialogCancel);
    AddControl(miDialogCancel, miDialogTextField, miDialogTextField, miDialogOK, miDialogOK);

    setInitialFocus(miAddButton);
    SetCancelCode(MENU_CODE_TO_NET_SERVERS_MENU);
};

void UI_NetEditServersMenu::ReloadScroll()
{
    miServerScroll->ClearItems();
    for (unsigned iServer = 0; iServer < netplay.savedServers.size(); iServer++) {
        ServerAddress* host = &netplay.savedServers[iServer];
        miServerScroll->Add(host->hostname == "steam:friends" ? "Steam Friends (invite)" : host->hostname);
    }
}

void UI_NetEditServersMenu::ShowDialog()
{
    miDialogTitle->setVisible(true);
    miDialogTextField->setVisible(true);
    miDialogOK->setVisible(true);
    miDialogCancel->setVisible(true);
}

void UI_NetEditServersMenu::HideDialog()
{
    miDialogTitle->setVisible(false);
    miDialogTextField->setVisible(false);
    miDialogOK->setVisible(false);
    miDialogCancel->setVisible(false);
}

void UI_NetEditServersMenu::Restore()
{
    if (m_savedCurrent)
        RestoreCurrent();

    SetCancelCode(MENU_CODE_TO_NET_SERVERS_MENU);
    currentState = DEFAULT;

    miInstructionsText1->SetText("");
    miInstructionsText2->SetText("");

    HideDialog();
    ReloadScroll();
}

void UI_NetEditServersMenu::onPressAdd()
{
    RememberCurrent();
    currentState = ADD;

    ShowDialog();
    setInitialFocus(miDialogTextField);
    SetCancelCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);
}

void UI_NetEditServersMenu::onPressEdit()
{
    if (netplay.savedServers.size() == 0)
        return;

    RememberCurrent();
    currentState = EDIT;

    setInitialFocus(miServerScroll);
    SetCancelCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);
    miServerScroll->Activate();

    miInstructionsText1->SetText("Select an entry");
    miInstructionsText2->SetText("to edit");
}

void UI_NetEditServersMenu::onPressDelete()
{
    if (netplay.savedServers.size() == 0)
        return;

    RememberCurrent();
    currentState = DELETE;

    setInitialFocus(miServerScroll);
    SetCancelCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);
    miServerScroll->Activate();

    miInstructionsText1->SetText("Select an entry");
    miInstructionsText2->SetText("to delete");
}

void UI_NetEditServersMenu::onEntrySelect()
{
    assert(netplay.savedServers.size() > miServerScroll->CurrentIndex());
    if (netplay.savedServers[miServerScroll->CurrentIndex()].hostname == "steam:friends")
        return; // This virtual entry is managed by Steam availability.

    switch (currentState) {
    case EDIT:
        dialogTextData = netplay.savedServers[miServerScroll->CurrentIndex()].hostname;
        miDialogTextField->Refresh();
        ShowDialog();
        setInitialFocus(miDialogTextField);
        SetCancelCode(MENU_CODE_TO_NET_ADDREMOVE_SERVER_MENU);
        break;

    case DELETE:
        netplay.savedServers.erase(netplay.savedServers.begin() + miServerScroll->CurrentIndex());
        ReloadScroll();
        miServerScroll->Activate();

        if (netplay.savedServers.size() == 0)
            Restore();

        break;

    default:
        // You should not reach this branch
        assert(false);
    }
}

void UI_NetEditServersMenu::onDialogOk()
{
    ServerAddress new_address;
    new_address.hostname = dialogTextData;

    switch (currentState) {
    case ADD:
        netplay.savedServers.push_back(new_address);
        break;

    case EDIT:
        assert(netplay.savedServers.size() > miServerScroll->CurrentIndex());
        netplay.savedServers[miServerScroll->CurrentIndex()] = new_address;
        break;

    default:
        // You should not reach this branch
        assert(false);
    }

    dialogTextData.clear();
    miDialogTextField->Refresh();
    Restore();
}