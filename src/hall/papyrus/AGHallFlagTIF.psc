;/ Sets a global to 1 as the line it is on begins: the Jarl's request (Balgruuf's order sets AGHallJarlAskedGlobal, Willem's
   word sets AGHallJarlWordSaidGlobal, which retires it). /;
ScriptName AGHallFlagTIF Extends TopicInfo Hidden

GlobalVariable Property Flag Auto

Function Fragment_0(ObjectReference akSpeakerRef)
	Flag.SetValue(1)
EndFunction
