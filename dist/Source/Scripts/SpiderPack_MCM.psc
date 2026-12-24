Scriptname SpiderPack_MCM extends SKI_ConfigBase
{SpiderPack's menu. The settings themselves, their texts and their limits come from SpiderPack.dll.}

int[] _option   ; what SkyUI calls each line on this page
int _first
int _count
int _reset
bool _changed

int Function First(int aiPage) global native
int Function Count(int aiPage) global native
int Function KindOf(int aiItem) global native
string Function Label(int aiItem) global native
string Function Help(int aiItem) global native
string Function Format(int aiItem) global native
float Function Low(int aiItem) global native
float Function High(int aiItem) global native
float Function Step(int aiItem) global native
float Function Normal(int aiItem) global native
float Function Value(int aiItem) global native
Function Change(int aiItem, float afValue) global native
Function ResetAll() global native
Function Use() global native
string Function Version() global native
string Function Mode() global native

int Function GetVersion()
	return 1
EndFunction

Event OnConfigInit()
	SetUp()
EndEvent

Event OnConfigOpen()
	SetUp()
	_changed = false
EndEvent

Function SetUp()
	ModName = "SpiderPack"
	Pages = new string[5]
	Pages[0] = "General"
	Pages[1] = "Lurking"
	Pages[2] = "Fighting"
	Pages[3] = "Trees and young"
	Pages[4] = "Technical"
EndFunction

Event OnConfigClose()
	If _changed
		_changed = false
		Use()
	EndIf
EndEvent

Event OnPageReset(string a_page)
	int page = Pages.Find(a_page)
	If page < 0
		page = 0
	EndIf
	_option = new int[64]
	_reset = -1
	_first = First(page)
	_count = Count(page)
	SetCursorFillMode(TOP_TO_BOTTOM)
	If _first < 0
		AddTextOption("SpiderPack.dll is not running, see SpiderPack.log", "")
		Return
	EndIf
	int i = 0
	While i < _count
		int item = _first + i
		int kind = KindOf(item)
		_option[i] = -1
		If kind == 0
			AddHeaderOption(Label(item))
		ElseIf kind == 1
			_option[i] = AddToggleOption(Label(item), Value(item) > 0.5)
		ElseIf kind == 2
			_option[i] = AddSliderOption(Label(item), Value(item), Format(item))
		Else
			SetCursorPosition(1)
		EndIf
		i += 1
	EndWhile
	If page == 0
		SetCursorPosition(1)
		AddHeaderOption("SpiderPack " + Version())
		AddTextOption(Mode(), "")
		_reset = AddTextOption("Everything back to normal", "Reset")
	EndIf
EndEvent

int Function ItemOf(int a_option)
	int i = _option.Find(a_option)
	If i < 0 || i >= _count
		Return -1
	EndIf
	Return _first + i
EndFunction

Function Put(int a_option, int aiItem, float afValue)
	Change(aiItem, afValue)
	_changed = true
	If KindOf(aiItem) == 1
		SetToggleOptionValue(a_option, afValue > 0.5)
	Else
		SetSliderOptionValue(a_option, afValue, Format(aiItem))
	EndIf
EndFunction

Event OnOptionSelect(int a_option)
	If a_option == _reset
		If ShowMessage("Set everything back to how SpiderPack.ini has it?")
			ResetAll()
			_changed = true
			ForcePageReset()
		EndIf
		Return
	EndIf
	int item = ItemOf(a_option)
	If item < 0
		Return
	EndIf
	float to = 1.0
	If Value(item) > 0.5
		to = 0.0
	EndIf
	Put(a_option, item, to)
EndEvent

Event OnOptionSliderOpen(int a_option)
	int item = ItemOf(a_option)
	If item < 0
		Return
	EndIf
	SetSliderDialogStartValue(Value(item))
	SetSliderDialogDefaultValue(Normal(item))
	SetSliderDialogRange(Low(item), High(item))
	SetSliderDialogInterval(Step(item))
EndEvent

Event OnOptionSliderAccept(int a_option, float a_value)
	int item = ItemOf(a_option)
	If item >= 0
		Put(a_option, item, a_value)
	EndIf
EndEvent

Event OnOptionDefault(int a_option)
	int item = ItemOf(a_option)
	If item >= 0
		Put(a_option, item, Normal(item))
	EndIf
EndEvent

Event OnOptionHighlight(int a_option)
	If a_option == _reset
		SetInfoText("Forgets every change made in this menu.")
		Return
	EndIf
	int item = ItemOf(a_option)
	If item >= 0
		SetInfoText(Help(item))
	EndIf
EndEvent
