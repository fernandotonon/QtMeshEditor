pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import AnimationControl 1.0
import PropertiesPanel 1.0

// ── Character (MPFB / MakeHuman body, epic #1232) ─────────────────────────────────────────────────────────────────────────
// Macro sliders (gender, age, muscle, weight, height, proportions), race, eyes, hair, clothes. Generate adds a new node; with Live
// on, releasing a slider swaps the character this panel made (one undo step each). The data (CC0, ~135 MB) downloads on first use.
Column {
    id: sec
    width: parent ? parent.width : 300
    spacing: 6
    property bool live: true
    property var macro: ({ gender: 0.5, age: 0.5, muscle: 0.5, weight: 0.5, height: 0.5, proportions: 0.5 })
    property string race: "caucasian"
    readonly property var raceNames: ["asian", "caucasian", "african"]

    function pick(box, names) { return box.currentIndex > 0 ? names[box.currentIndex - 1] : "" }
    function settings() {
        var s = { gender: macro.gender, age: macro.age, muscle: macro.muscle, weight: macro.weight, height: macro.height,
                  proportions: macro.proportions, race: race, expressions: true }
        var eye = pick(eyeBox, MpfbController.eyeColours); if (eye !== "") s.eyes = eye
        var brow = pick(browBox, MpfbController.eyebrowNames); if (brow !== "") s.eyebrows = brow
        var hair = pick(hairBox, MpfbController.hairNames); s.hair = hair === "" ? "none" : hair
        var clothes = []
        var o = pick(outfitBox, MpfbController.outfits); if (o !== "") clothes.push(o)
        var sh = pick(shoeBox, MpfbController.shoes); if (sh !== "") clothes.push(sh)
        var h = pick(hatBox, MpfbController.hats); if (h !== "") clothes.push(h)
        s.clothes = clothes
        return s
    }
    function generate(replace) { var err = MpfbController.generate(settings(), replace); return err }
    function liveUpdate() { if (live && MpfbController.hasCharacter()) generate(true) }

    component Label: Text {
        color: AnimationControlController.textColor
        font.pixelSize: 11
        verticalAlignment: Text.AlignVCenter
    }
    component Note: Text {
        width: sec.width
        wrapMode: Text.WordWrap
        color: AnimationControlController.textColor
        opacity: 0.7
        font.pixelSize: 11
    }
    component ToolBtn: Rectangle {
        property string label: ""
        property bool enabled: true
        property bool accent: false
        signal clicked()
        width: Math.max(28, lblT.implicitWidth + 12); height: 22; radius: 3
        color: accent ? AnimationControlController.highlightColor
             : maT.pressed ? Qt.darker(AnimationControlController.buttonColor, 1.3)
             : maT.containsMouse ? Qt.lighter(AnimationControlController.buttonColor, 1.15)
             : AnimationControlController.buttonColor
        border.color: AnimationControlController.borderColor; border.width: 1
        opacity: enabled ? 1.0 : 0.4
        Accessible.role: Accessible.Button
        Accessible.name: label
        Text { id: lblT; anchors.centerIn: parent; text: parent.label; color: AnimationControlController.buttonTextColor; font.pixelSize: 11 }
        MouseArea { id: maT; anchors.fill: parent; hoverEnabled: true; enabled: parent.enabled; onClicked: parent.clicked() }
    }
    component MacroSlider: Row {
        id: mrow
        property string key: ""
        property string title: ""
        spacing: 4
        Label { width: 74; height: 22; text: mrow.title }
        Slider {
            id: sl
            width: sec.width - 74 - 36 - 12
            height: 22
            from: 0; to: 1; stepSize: 0.01
            value: sec.macro[mrow.key]
            onMoved: { var m = sec.macro; m[mrow.key] = value; sec.macro = m }
            onPressedChanged: if (!pressed) sec.liveUpdate()
        }
        Label { width: 32; height: 22; horizontalAlignment: Text.AlignRight; text: sl.value.toFixed(2) }
    }
    component PickRow: Row {
        id: prow
        property string title: ""
        property alias box: cb
        property var names: []
        spacing: 4
        Label { width: 74; height: 22; text: prow.title }
        ThemedComboBox {
            id: cb
            width: sec.width - 74 - 4; height: 22; font.pixelSize: 11
            model: ["(none)"].concat(prow.names)
            onActivated: sec.liveUpdate()
        }
    }

    Note { text: "A rigged human from the MakeHuman / MPFB body (CC0 data): age, gender, build and race sliders, skin, eyes, hair and clothes, with the 52 ARKit face shapes as morph targets. Generate adds a character; Ctrl+Z removes it." }

    Row {
        spacing: 6
        ToolBtn { label: MpfbController.dataPresent ? "Generate" : "Download data and generate"; accent: true; enabled: !MpfbController.busy
                  onClicked: { var e = sec.generate(MpfbController.hasCharacter()); if (e !== "" && e !== "busy") console.warn(e) } }
        ToolBtn { label: "New"; enabled: !MpfbController.busy; onClicked: sec.generate(false) }
        InspectorLive { }
    }
    component InspectorLive: CheckBox {
        text: "Live"
        checked: sec.live
        onToggled: sec.live = checked
        contentItem: Text { text: parent.text; color: AnimationControlController.textColor; font.pixelSize: 11; leftPadding: parent.indicator.width + 6; verticalAlignment: Text.AlignVCenter }
    }
    Note { visible: MpfbController.status !== ""; text: MpfbController.status }

    MacroSlider { key: "gender"; title: "Gender" }
    MacroSlider { key: "age"; title: "Age" }
    MacroSlider { key: "muscle"; title: "Muscle" }
    MacroSlider { key: "weight"; title: "Weight" }
    MacroSlider { key: "height"; title: "Height" }
    MacroSlider { key: "proportions"; title: "Proportions" }
    Row {
        spacing: 4
        Label { width: 74; height: 22; text: "Race" }
        ThemedComboBox {
            width: sec.width - 74 - 4; height: 22; font.pixelSize: 11
            model: sec.raceNames
            currentIndex: sec.raceNames.indexOf(sec.race)
            onActivated: { sec.race = sec.raceNames[currentIndex]; sec.liveUpdate() }
        }
    }
    PickRow { id: eyeRow; title: "Eyes"; names: MpfbController.eyeColours }
    PickRow { id: browRow; title: "Eyebrows"; names: MpfbController.eyebrowNames }
    PickRow { id: hairRow; title: "Hair"; names: MpfbController.hairNames }
    PickRow { id: outfitRow; title: "Outfit"; names: MpfbController.outfits }
    PickRow { id: shoeRow; title: "Shoes"; names: MpfbController.shoes }
    PickRow { id: hatRow; title: "Hat"; names: MpfbController.hats }
    readonly property var eyeBox: eyeRow.box
    readonly property var browBox: browRow.box
    readonly property var hairBox: hairRow.box
    readonly property var outfitBox: outfitRow.box
    readonly property var shoeBox: shoeRow.box
    readonly property var hatBox: hatRow.box
}
