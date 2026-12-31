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
    // race mix (relative weights, normalised by the generator): the body blends the three race shapes
    property var race: ({ asian: 0.0, caucasian: 1.0, african: 0.0 })
    property string skinTone: ""        // "" = the skin texture picked from age / gender / race as it is; "#rrggbb" re-colours it
    property string hairTone: ""        // "" = the style's own colour
    readonly property var skinTones: ["#f3d5c0", "#e8bd9c", "#d9a47c", "#c68863", "#a96f4a", "#8a5738", "#6b4128", "#4a2c1b", "#33201a"]
    readonly property var raceLabels: ({ asian: "Asian", caucasian: "Caucasian", african: "African" })

    function pick(box, names) { return box.currentIndex > 0 ? names[box.currentIndex - 1] : "" }
    function settings() {
        var s = { gender: macro.gender, age: macro.age, muscle: macro.muscle, weight: macro.weight, height: macro.height,
                  proportions: macro.proportions, race_weights: [race.asian, race.caucasian, race.african], expressions: true }
        if (skinTone !== "") s.skin = skinTone
        if (hairTone !== "") s.hair_colour = hairTone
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
        width: Math.max(28, lblT.implicitWidth + 20); height: 26; radius: 3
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
    // Inspector-styled slider / checkbox (the stock Qt Quick ones clash with the panel; the originals live in PropertiesPanel.qml
    // and are not visible from this dynamically loaded file)
    component InspectorSlider: Slider {
        id: isRoot
        implicitHeight: 22
        background: Rectangle {
            x: isRoot.leftPadding
            y: isRoot.topPadding + isRoot.availableHeight / 2 - height / 2
            width: isRoot.availableWidth; height: 4; radius: 2
            color: AnimationControlController.inputColor
            border.color: AnimationControlController.borderColor
            border.width: 1
            Rectangle { width: isRoot.visualPosition * parent.width; height: parent.height; radius: 2; color: AnimationControlController.highlightColor }
        }
        handle: Rectangle {
            x: isRoot.leftPadding + isRoot.visualPosition * (isRoot.availableWidth - width)
            y: isRoot.topPadding + isRoot.availableHeight / 2 - height / 2
            width: 12; height: 14; radius: 3
            color: isRoot.pressed || isRoot.hovered ? AnimationControlController.highlightColor : AnimationControlController.headerColor
            border.color: isRoot.activeFocus ? AnimationControlController.highlightColor : AnimationControlController.borderColor
            border.width: isRoot.activeFocus ? 2 : 1
        }
    }
    component MacroSlider: Row {
        id: mrow
        property string key: ""
        property string title: ""
        spacing: 4
        Label { width: 74; height: 22; text: mrow.title }
        InspectorSlider {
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
        property string thumbKind: ""      // hair / clothes / eyebrows: the dropdown shows each asset's thumbnail
        property alias box: cb
        property var names: []
        property string preferred: ""      // selected when the list arrives
        onNamesChanged: Qt.callLater(function() { var i = prow.names.indexOf(prow.preferred); if (prow.preferred !== "" && i >= 0) cb.currentIndex = i + 1 })
        Component.onCompleted: namesChanged()
        spacing: 4
        Label { width: 74; height: 26; text: prow.title }
        ThemedComboBox {
            id: cb
            width: sec.width - 74 - 4; height: 26; font.pixelSize: 11
            model: ["(none)"].concat(prow.names)
            onActivated: sec.liveUpdate()
            delegate: ItemDelegate {
                id: opt
                required property int index
                width: ListView.view ? ListView.view.width : cb.width
                height: prow.thumbKind !== "" && index > 0 ? 52 : 30
                hoverEnabled: true
                highlighted: cb.highlightedIndex === index
                contentItem: Row {
                    spacing: 8
                    Image {
                        visible: prow.thumbKind !== "" && opt.index > 0
                        width: visible ? 44 : 0; height: 44
                        fillMode: Image.PreserveAspectFit
                        source: visible ? MpfbController.thumbnail(prow.thumbKind, prow.names[opt.index - 1]) : ""
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: cb.textAt(opt.index)
                        font.pixelSize: 12
                        font.bold: cb.currentIndex === opt.index
                        color: AnimationControlController.textColor
                    }
                }
                background: Rectangle { color: opt.highlighted || opt.hovered ? AnimationControlController.highlightColor : "transparent"; radius: 3; opacity: opt.highlighted || opt.hovered ? 0.5 : 1 }
            }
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
        id: itcb
        text: "Live"
        spacing: 6
        checked: sec.live
        onToggled: sec.live = checked
        indicator: Rectangle {
            x: itcb.leftPadding; y: itcb.height / 2 - height / 2
            implicitWidth: 16; implicitHeight: 16; radius: 2
            color: itcb.checked ? AnimationControlController.highlightColor : AnimationControlController.inputColor
            border.color: itcb.activeFocus ? AnimationControlController.highlightColor : AnimationControlController.borderColor
            border.width: itcb.activeFocus ? 2 : 1
            Text { anchors.centerIn: parent; visible: itcb.checked; text: "✓"; color: AnimationControlController.textColor; font.pixelSize: 12; font.bold: true }
        }
        contentItem: Text { text: itcb.text; color: AnimationControlController.textColor; font.pixelSize: 11; leftPadding: itcb.indicator.width + itcb.spacing; verticalAlignment: Text.AlignVCenter }
    }
    Note { visible: MpfbController.status !== ""; text: MpfbController.status }

    MacroSlider { key: "gender"; title: "Gender" }
    MacroSlider { key: "age"; title: "Age" }
    MacroSlider { key: "muscle"; title: "Muscle" }
    MacroSlider { key: "weight"; title: "Weight" }
    MacroSlider { key: "height"; title: "Height" }
    MacroSlider { key: "proportions"; title: "Proportions" }
    component RaceSlider: Row {
        id: rrow
        property string key: ""
        spacing: 4
        Label { width: 74; height: 22; text: sec.raceLabels[rrow.key] }
        InspectorSlider {
            id: rsl
            width: sec.width - 74 - 36 - 12
            height: 22
            from: 0; to: 1; stepSize: 0.01
            value: sec.race[rrow.key]
            onMoved: { var r = Object.assign({}, sec.race); r[rrow.key] = value; sec.race = r }
            onPressedChanged: if (!pressed) sec.liveUpdate()
        }
        Label { width: 32; height: 22; horizontalAlignment: Text.AlignRight; text: rsl.value.toFixed(2) }
    }
    RaceSlider { key: "asian" }
    RaceSlider { key: "caucasian" }
    RaceSlider { key: "african" }
    component ToneRow: Row {
        id: trow
        property string title: ""
        property var tones: []
        property string current: ""
        signal chosen(string value)
        spacing: 4
        Label { width: 74; height: 22; text: trow.title }
        Flow {
            width: sec.width - 74 - 4
            spacing: 4
            Rectangle {   // "as is"
                width: 20; height: 20; radius: 3; color: "transparent"
                border.width: trow.current === "" ? 2 : 1
                border.color: trow.current === "" ? AnimationControlController.highlightColor : AnimationControlController.borderColor
                Text { anchors.centerIn: parent; text: "A"; color: AnimationControlController.textColor; font.pixelSize: 10 }
                HoverHandler { id: autoHover }
                ToolTip.visible: autoHover.hovered; ToolTip.delay: 400; ToolTip.text: "Automatic"
                MouseArea { anchors.fill: parent; onClicked: trow.chosen("") }
            }
            Repeater {
                model: trow.tones
                delegate: Rectangle {
                    id: tsw
                    required property var modelData
                    width: 20; height: 20; radius: 3; color: modelData
                    border.width: trow.current === modelData ? 2 : 1
                    border.color: trow.current === modelData ? AnimationControlController.highlightColor : AnimationControlController.borderColor
                    MouseArea { anchors.fill: parent; onClicked: trow.chosen(tsw.modelData) }
                }
            }
            Rectangle {   // custom
                width: 20; height: 20; radius: 3; color: AnimationControlController.buttonColor; border.width: 1; border.color: AnimationControlController.borderColor
                Text { anchors.centerIn: parent; text: "…"; color: AnimationControlController.buttonTextColor; font.pixelSize: 12 }
                HoverHandler { id: pickHover }
                ToolTip.visible: pickHover.hovered; ToolTip.delay: 400; ToolTip.text: "Pick a custom colour"
                MouseArea { anchors.fill: parent; onClicked: { var v = MpfbController.pickColour(trow.current !== "" ? trow.current : "#c68863"); if (v !== "") trow.chosen(v) } }
            }
        }
    }
    ToneRow { title: "Skin tone"; tones: sec.skinTones; current: sec.skinTone; onChosen: function(v) { sec.skinTone = v; sec.liveUpdate() } }
    PickRow { id: eyeRow; title: "Eyes"; names: MpfbController.eyeColours }
    PickRow { id: browRow; title: "Eyebrows"; thumbKind: "eyebrows"; preferred: "eyebrow001"; names: MpfbController.eyebrowNames }
    PickRow { id: hairRow; title: "Hair"; thumbKind: "hair"; preferred: "ponytail01"; names: MpfbController.hairNames }
    ToneRow {
        title: "Hair colour"
        tones: { var out = []; var p = MpfbController.hairColourPresets; for (var i = 0; i < p.length; ++i) out.push(p[i].colour); return out }
        current: sec.hairTone
        onChosen: function(v) { sec.hairTone = v; sec.liveUpdate() }
    }
    PickRow { id: outfitRow; title: "Outfit"; thumbKind: "clothes"; preferred: "female_casualsuit01"; names: MpfbController.outfits }
    PickRow { id: shoeRow; title: "Shoes"; thumbKind: "clothes"; names: MpfbController.shoes }
    PickRow { id: hatRow; title: "Hat"; thumbKind: "clothes"; names: MpfbController.hats }
    readonly property var eyeBox: eyeRow.box
    readonly property var browBox: browRow.box
    readonly property var hairBox: hairRow.box
    readonly property var outfitBox: outfitRow.box
    readonly property var shoeBox: shoeRow.box
    readonly property var hatBox: hatRow.box
}
