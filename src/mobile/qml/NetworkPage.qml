import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Network sync: send (share this library) and receive (pull from another device into the open folder).
Page {
   id: page
   StackView.onActivated: list.forceActiveFocus( Qt.TabFocusReason )

   property string code: ""

   readonly property var rows: {
      const list = [ { kind: "share" } ]
      sync.found.forEach( ( f, i ) => list.push( { kind: "found", index: i, label: f.text } ) )
      return list.concat( [
         { kind: "host", label: "Other device: address" },
         { kind: "port", label: "Other device: port" },
         { kind: "code", label: "Other device: pairing code (6 digits)" },
         { kind: "pull" }
      ] )
   }

   Component.onCompleted: sync.startFinding()
   Component.onDestruction: sync.stopFinding()

   Component { id: reviewPage; SyncReviewPage {} }

   function show( aMessage ) {
      notice.message = aMessage
      notice.open()
   }

   function activateRow( aKind, aIndex ) {
      if ( aKind === "share" ) {
         if ( sync.sharing )
            sync.stopSharing()
         else if ( !sync.startSharing() )
            show( sync.error )
      } else if ( aKind === "pull" ) {
         sync.pull( sync.host, parseInt( sync.port ), page.code )
      } else if ( aKind === "found" ) {
         sync.choose( aIndex )
         fieldDialog.kind = "code"
         fieldDialog.title = "Pairing code"
         fieldDialog.value = page.code
         fieldDialog.open()
      } else {
         fieldDialog.kind = aKind
         fieldDialog.title = aKind === "host" ? "Address" : aKind === "port" ? "Port" : "Pairing code"
         fieldDialog.value = aKind === "host" ? sync.host : aKind === "port" ? sync.port : page.code
         fieldDialog.open()
      }
   }

   Connections {
      target: sync
      function onPlanned( aOk ) {
         if ( !aOk )
            page.show( sync.error )
         else if ( sync.items.length === 0 )
            page.show( "Nothing to sync: this folder is up to date." )
         else
            page.StackView.view.push( reviewPage )
      }
   }

   AskDialog {
      id: notice
      choices: [ "OK" ]
      onClosed: list.forceActiveFocus( Qt.TabFocusReason )
   }

   FieldDialog {
      id: fieldDialog
      property string kind
      onCommitted: ( aText ) => {
         if ( kind === "host" )
            sync.host = aText
         else if ( kind === "port" )
            sync.port = aText
         else
            page.code = aText.trim().toUpperCase()
      }
      onClosed: list.forceActiveFocus( Qt.TabFocusReason )
   }

   header: ToolBar {
      RowLayout {
         anchors.fill: parent

         BarButton {
            id: backBtn
            text: "Back"
            enabled: !sync.busy
            onClicked: page.StackView.view.pop()
            KeyNavigation.down: list
         }
         Label {
            Layout.fillWidth: true
            text: "Network sync"
            font.pixelSize: 20
         }
      }
   }

   footer: ColumnLayout {
      spacing: 0
      visible: sync.busy

      ProgressBar {
         Layout.fillWidth: true
         indeterminate: true
      }
      RowLayout {
         Label {
            Layout.fillWidth: true
            padding: 8
            text: sync.message.length > 0 ? sync.message : "Working..."
            elide: Text.ElideMiddle
         }
         BarButton {
            text: "Cancel"
            onClicked: sync.cancel()
         }
      }
   }

   ListView {
      id: list
      anchors.fill: parent
      clip: true
      model: page.rows
      enabled: !sync.busy
      KeyNavigation.up: backBtn

      delegate: ItemDelegate {
         id: row
         width: ListView.view.width
         highlighted: ListView.isCurrentItem

         readonly property string kind: modelData.kind
         readonly property bool isValue: kind === "host" || kind === "port" || kind === "code"
         readonly property string title: kind === "share" ? ( sync.sharing ? "Stop sharing" : "Send: share this library" )
                                         : kind === "pull" ? "Receive: sync from the other device"
                                         : modelData.label
         readonly property string detail: kind === "host" ? sync.host
                                          : kind === "port" ? sync.port
                                          : kind === "code" ? page.code
                                          : kind === "pull" ? "Reads what the other device shares into the open folder."
                                          : kind === "found" ? "Found on this network. Tap, then enter its code."
                                          : sync.sharing ? "Address: " + sync.shareAddress + "\nPort: " + sync.sharePort
                                                           + "\nPairing code: " + sync.shareCode
                                                           + ( sync.shareNote.length > 0 ? "\n" + sync.shareNote : "" )
                                          : "Lets another device read this folder. Keep this screen open."

         contentItem: ColumnLayout {
            spacing: 0

            Label {
               Layout.fillWidth: true
               text: row.title
               font.pixelSize: row.isValue ? 12 : 16
               opacity: row.isValue ? 0.7 : 1
            }
            Label {
               Layout.fillWidth: true
               text: row.detail.length > 0 ? row.detail : "-"
               font.pixelSize: row.isValue ? 16 : 12
               opacity: row.isValue ? 1 : 0.7
               wrapMode: Text.Wrap
            }
         }

         onClicked: {
            list.currentIndex = index
            page.activateRow( kind, modelData.index )
         }
      }
   }
}
