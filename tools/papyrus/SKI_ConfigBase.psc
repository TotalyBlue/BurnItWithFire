Scriptname SKI_ConfigBase extends SKI_QuestBase Hidden
{Only the signatures of SkyUI's script that Blu3_BurnItWithFire_MCM.psc uses.}
string Property ModName Auto
string[] Property Pages Auto
int Property LEFT_TO_RIGHT = 1 AutoReadOnly
int Property TOP_TO_BOTTOM = 2 AutoReadOnly
Event OnConfigInit()
EndEvent
Event OnConfigOpen()
EndEvent
Event OnConfigClose()
EndEvent
Event OnPageReset(string a_page)
EndEvent
Event OnOptionHighlight(int a_option)
EndEvent
Event OnOptionSelect(int a_option)
EndEvent
Event OnOptionDefault(int a_option)
EndEvent
Event OnOptionSliderOpen(int a_option)
EndEvent
Event OnOptionSliderAccept(int a_option, float a_value)
EndEvent
Function ForcePageReset()
EndFunction
Function SetInfoText(string a_text)
EndFunction
Function SetCursorPosition(int a_position)
EndFunction
Function SetCursorFillMode(int a_fillMode)
EndFunction
int Function AddHeaderOption(string a_text, int a_flags = 0)
EndFunction
int Function AddTextOption(string a_text, string a_value, int a_flags = 0)
EndFunction
int Function AddToggleOption(string a_text, bool a_checked, int a_flags = 0)
EndFunction
int Function AddSliderOption(string a_text, float a_value, string a_formatString = "{0}", int a_flags = 0)
EndFunction
Function SetToggleOptionValue(int a_option, bool a_checked, bool a_noUpdate = false)
EndFunction
Function SetSliderOptionValue(int a_option, float a_value, string a_formatString = "{0}", bool a_noUpdate = false)
EndFunction
Function SetSliderDialogStartValue(float a_value)
EndFunction
Function SetSliderDialogDefaultValue(float a_value)
EndFunction
Function SetSliderDialogRange(float a_minValue, float a_maxValue)
EndFunction
Function SetSliderDialogInterval(float a_value)
EndFunction
bool Function ShowMessage(string a_message, bool a_withCancel = true, string a_acceptLabel = "$Accept", string a_cancelLabel = "$Cancel")
EndFunction
