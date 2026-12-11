;/ The adventurers' class idles (the adventurers expansion): as a line begins, it becomes the last one said and the two
   before it move down. Each idle's conditions refuse the three last said, by any adventurer, so one line is not heard
   from adventurer after adventurer. /;
ScriptName AGAdvIdleTIF Extends TopicInfo Hidden

GlobalVariable Property Last1 Auto
GlobalVariable Property Last2 Auto
GlobalVariable Property Last3 Auto
Float Property LineId Auto   ; this idle's own number (its INFO's ID in the plugin)

Function Fragment_Said(ObjectReference akSpeakerRef)
	Last3.SetValue(Last2.GetValue())
	Last2.SetValue(Last1.GetValue())
	Last1.SetValue(LineId)
EndFunction
