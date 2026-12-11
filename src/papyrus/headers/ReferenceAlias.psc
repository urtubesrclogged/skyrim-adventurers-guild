;/ Compile-time declarations only: the game's ReferenceAlias script, trimmed to the members this mod's scripts call.
   The game's own script is what runs. /;
ScriptName ReferenceAlias Extends Alias Hidden
ObjectReference Function GetReference() native
Function ForceRefTo(ObjectReference akNewRef) native
Function Clear() native
