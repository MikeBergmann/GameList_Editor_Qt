import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The systems the other device would change here, all ticked; Sync writes the ticked ones.
Page {
   id: page
   StackView.onActivated: list.forceActiveFocus( Qt.TabFocusReason )

   property int picked: 0

   ListModel { id: picks }

   function fill() {
      picks.clear()
      picked = 0
      for ( const row of sync.items ) {
         picks.append( { label: row.text, details: row.details, usable: row.enabled, ticked: row.enabled } )
         if ( row.enabled )
            ++picked
      }
   }

   Component.onCompleted: fill()

   Connections {
      target: sync
      function onFinished( aOk ) {
         result.success = aOk
         result.message = sync.report
         result.open()
      }
   }

   Component { id: detailsPage; TextPage {} }

   function showDetails() {
      const row = picks.get( list.currentIndex )
      if ( !row )
         return
      const escaped = row.details.replace( /&/g, "&amp;" ).replace( /</g, "&lt;" ).replace( />/g, "&gt;" )
      page.StackView.view.push( detailsPage, { title: "Details", html: "<p style='white-space: pre-wrap'>" + escaped + "</p>" } )
   }

   function setAll( aTicked ) {
      picked = 0
      for ( let i = 0; i < picks.count; ++i ) {
         const on = aTicked && picks.get( i ).usable
         picks.setProperty( i, "ticked", on )
         if ( on )
            ++picked
      }
   }

   function toggle( aIndex ) {
      const row = picks.get( aIndex )
      if ( !row || !row.usable )
         return
      const now = !row.ticked
      picks.setProperty( aIndex, "ticked", now )
      picked += now ? 1 : -1
   }

   function usableCount() {
      let n = 0
      for ( let i = 0; i < picks.count; ++i )
         if ( picks.get( i ).usable )
            ++n
      return n
   }

   function apply() {
      const rows = []
      for ( let i = 0; i < picks.count; ++i )
         if ( picks.get( i ).ticked )
            rows.push( i )
      sync.apply( rows )
   }

   AskDialog {
      id: result
      property bool success: false
      choices: [ "OK" ]
      onClosed: {
         if ( success )
            page.StackView.view.pop()
         else
            list.forceActiveFocus( Qt.TabFocusReason )
      }
   }

   header: ToolBar {
      RowLayout {
         anchors.fill: parent

         BarButton {
            id: backBtn
            text: "Back"
            enabled: !sync.busy
            onClicked: page.StackView.view.pop()
            KeyNavigation.right: detailsBtn
            KeyNavigation.down: list
         }
         Label {
            Layout.fillWidth: true
            text: "Sync from the other device"
            font.pixelSize: 20
            elide: Text.ElideRight
         }
         BarButton {
            id: detailsBtn
            text: "Details"
            enabled: picks.count > 0 && !sync.busy
            onClicked: page.showDetails()
            KeyNavigation.left: backBtn
            KeyNavigation.right: allBtn
            KeyNavigation.down: list
         }
         BarButton {
            id: allBtn
            text: page.picked === page.usableCount() ? "None" : "All"
            enabled: !sync.busy
            onClicked: page.setAll( page.picked !== page.usableCount() )
            KeyNavigation.left: detailsBtn
            KeyNavigation.right: applyBtn
            KeyNavigation.down: list
         }
         BarButton {
            id: applyBtn
            text: "Sync"
            enabled: page.picked > 0 && !sync.busy
            onClicked: page.apply()
            KeyNavigation.left: allBtn
            KeyNavigation.down: list
         }
      }
   }

   footer: ColumnLayout {
      spacing: 0

      ProgressBar {
         Layout.fillWidth: true
         visible: sync.busy
         from: 0
         to: Math.max( 1, sync.total )
         value: sync.progress
      }
      RowLayout {
         Label {
            Layout.fillWidth: true
            padding: 8
            text: sync.busy ? sync.message : page.picked + " of " + picks.count + " selected."
            elide: Text.ElideMiddle
         }
         BarButton {
            text: "Cancel"
            visible: sync.busy
            onClicked: sync.cancel()
         }
      }
   }

   ColumnLayout {
      anchors.fill: parent
      spacing: 0

      Label {
         Layout.fillWidth: true
         padding: 8
         text: "Stop EmulationStation or LaunchBox on this device first: they rewrite their game lists. Games only here are kept; favorites and play counts stay per device.\n" + sync.notes
         wrapMode: Text.Wrap
         font.pixelSize: 13
         opacity: 0.8
      }

      ListView {
         id: list
         Layout.fillWidth: true
         Layout.fillHeight: true
         clip: true
         enabled: !sync.busy
         model: picks
         KeyNavigation.up: backBtn

         // A on the pad ticks the current row; tapping a row only selects it, for Details.
         Keys.onReturnPressed: page.toggle( currentIndex )
         Keys.onEnterPressed: page.toggle( currentIndex )

         delegate: ItemDelegate {
            id: row
            required property int index
            required property string label
            required property bool usable
            required property bool ticked

            width: ListView.view.width
            highlighted: ListView.isCurrentItem
            onClicked: list.currentIndex = index

            contentItem: RowLayout {
               Label {
                  Layout.fillWidth: true
                  text: row.label
                  wrapMode: Text.Wrap
                  verticalAlignment: Text.AlignVCenter
                  opacity: row.usable ? 1 : 0.5
               }
               CheckBox {
                  enabled: row.usable
                  focusPolicy: Qt.NoFocus
                  checked: row.ticked
                  onClicked: {
                     list.currentIndex = row.index
                     page.toggle( row.index )
                  }
               }
            }
         }
      }
   }
}
