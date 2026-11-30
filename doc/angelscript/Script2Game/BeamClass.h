namespace Script2Game {

/** \addtogroup ScriptSideAPIs
 *  @{
 */    

/** \addtogroup Script2Game
 *  @{
 */    

 /**
  * @brief Binding of RoR::Actor; a softbody-physics gameplay object, can be anything from soda can to space shuttle.
  */
class BeamClass
{
public:

    /// @name Physics state
    /// @{
    // PLEASE maintain the same ordering as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'
    
    TruckState getTruckState();
    
    /**
    * Get vehicle absolute position
    */
    vector3 getPosition();
    
    /**
    * @deprecated Alias of `getPosition()`
    */
    vector3 getVehiclePosition();
    
    /**
     * Returns the angle in which the truck is heading.
     */  
    float getRotation();
    
    /**
     * Returns the angle in which the truck is heading.
     */
    float getHeadingDirectionAngle();
    
    /**
    * Orientation on all axes packed to single quaternion. Use `getYaw()`, `getPitch()` and `getRoll()` for individual rotations in radians.
    */
    quaternion getOrientation();
    
    /**
    * Returns the current physical speed of the vehicle, in meters per second.
    */
    float getSpeed();
    
    /**
     * Gets the G-forces that this truck is currently experiencing.
     * @return a vector3 representing the G-forces
     */
    vector3 getGForces();

    /**
     * Gets the total mass of the truck.
     * @param withLocked if true, the mass of everything locked to the truck will be added to the mass of the truck.
     */
    float getTotalMass(bool withLocked);

    /**
     * @return The current dry mass of the truck, in kilograms.
     */
    float getDryMass();

    /**
     * @return The current load mass of the truck, in kilograms.
     */
    float getLoadedMass();

    /**
     * @return The initial dry mass of the truck, in kilograms
     */
    float getInitialDryMass();

    /**
     * @return The initial load mass of the truck, in kilograms
     */
    float getInitialLoadedMass();

    /**
     * Gets the total amount of nodes of the truck.
     */
    int getNodeCount();
    
    /**
     * Returns the position of the node
     * @param the number of the node (counts from 0, see `getNodeCount()`)
     * @return vector3 of the world position for the node
     */
    vector3 getNodePosition(int nodeNumber); 
    
    /**
     * Returns the initial mass of the node
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @return The node's initial mass, in kilograms
     */	
    float getNodeInitialMass(int nodeNumber);

    /**
     * Returns the current mass of the node
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @return The node's current mass, in kilograms
     */
    float getNodeMass(int nodeNumber);

    /**
     * Returns the velocity vector of the node.
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @return The node's current velocity vector
     */
    vector3 getNodeVelocity(int nodeNumber);

    /**
     * Returns the sum of all the forces applied to the node.
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @return The node's current force vector.
     */
    vector3 getNodeForces(int nodeNumber);

    /**
     * Returns the mass options of the node.
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @param loaded Reference parameter. Indicates whether the node bears a part of the cargo load.
     * @param overrideMass Reference parameter. Indicates whether the node mass can be overriden.
     * @return The node's mass options (using the reference parameters).
     */
    void getNodeMassOptions(int nodeNumber, bool& loaded, bool& overrideMass);

    /**
     * Is node marked as wheel rim? Note some wheel models use only tire nodes. See https://docs.rigsofrods.org/vehicle-creation/fileformat-truck/#wheels
     * @param the number of the node (counts from 0, see `getNodeCount()`)
     * @return True if the node is a wheel rim.
     */	
    bool isNodeWheelRim(int nodeNumber);     
    
    /**
     * Is node marked as wheel tire? Note some wheel models use only tire nodes. See https://docs.rigsofrods.org/vehicle-creation/fileformat-truck/#wheels
     * @param the number of the node (counts from 0, see `getNodeCount()`)
     * @return True if this is a tire node.
     */	
    bool isNodeWheelTire(int nodeNumber);
    
    /**
     * Gets the total amount of nodes of the wheels of the truck.
     */
    int getWheelNodeCount();    
    
    /**
     * Gets the current wheel speed of the vehicle.
     */
    float getWheelSpeed();   

    /**
     * Resets the truck.
     * @param reset_position true if you want to keep the truck at the current position.
     *        (otherwise, it will be moved to its origin position)
     */
    void reset(bool keep_position);

    /**
     * @return The air brake (speed brake) level for aircraft, from 0 (no braking) to 5 (maximum braking).
     */
    float getAirbrakeIntensity();

    /**
     * @return The flaps level for aircraft, from 0 (flaps up) to 5 (flaps fully down).
     */
    int getAircraftFlaps();
    
    //! @}
    
    /// @name Physics editing
    /// @{
    // PLEASE maintain the same ordering as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'  
    
    /**
     * Scales the truck.
     */
    void scaleTruck(float ratio);
    
    /**
     * Sets the dry mass of the truck.
     * @note Use `recalculateNodeMasses()` to make your changes effective.
     */
    void setMass(float m);

    /**
     * @brief Sets the load mass of the truck.
     * @note Use `recalculateNodeMasses()` to make your changes effective.
     */
    void setLoadedMass(float loadMass);

    /**
     * @brief Overrides the node's mass.
     * @note If the node bears a part of the load mass (is marked with the `l` option) and its mass can't be overriden, this function has no effect.
     * @note Use `recalculateNodeMasses()` to make your changes effective.
     * @warning This function might break the N/B if you set the wrong mass. Always set masses adequate to the truck you're working on!
     */
    void setNodeMass(int nodeNumber, float mass);

    /**
     * Sets the mass options of the node.
     * @param nodeNumber The number of the node (counts from 0, see `getNodeCount()`)
     * @param loaded Allows the node to bear a part of the cargo load.
     * @param overrideMass Allows the node mass to be overriden.
     * @note Use `recalculateNodeMasses()` to make your changes effective.
     */
    void setNodeMassOptions(int nodeNumber, bool loaded, bool overrideMass);

    /**
     * Allows advanced users to set physics settings directly, including some not accessible from rig-def file format.
     * HAZARDOUS - values may not be checked; Pay attention to 'safe values' at each attribute description.
     */
    void setSimAttribute(ActorSimAttr attr, float val);

    float getSimAttribute(ActorSimAttr attr);

    /**
     * Allows advanced users to set physics settings directly, including some not accessible from rig-def file format.
     * HAZARDOUS - values may not be checked; Pay attention to 'safe values' at each attribute description.
     */
    void setIndexedSimAttribute(ActorSimAttr attr, float val, int index);

    float getIndexedSimAttribute(ActorSimAttr attr, int index);

    /**
     * @brief Recalculates the masses of all the nodes.
     * @warning Do not call this function repeatedly! Otherwise, performance might be degraded.
     */
    void recalculateNodeMasses();

    /**
     * @brief Sets the air braking level for aircraft, from 0 (no braking) to 5 (maximum braking).
     */
    void setAirbrakeIntensity(float level);

    /**
     * @brief Sets the flaps level for aircraft, from 0 (flaps up) to 5 (flaps fully down).
     */
    void setAircraftFlaps(int level);

    void wakeUp();

    void sendToSleep();
    
    //! @}
    
    /// @name User interaction
    /// @{
    // PLEASE maintain the same ordering as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'  

    /**
     * Returns whether the parking brake is engaged.
     */
    bool getParkingBrake();

    /**
     * Returns whether traction control is enabled.
     */
    bool getTractionControl();

    /**
     * Returns whether the anti-lock brake system (ABS) is enabled.
     */
    bool getAntiLockBrake();

    /**
     * Returns whether cruise control is engaged.
     */
    bool getCruiseControl();

    /**
     * Toggles the parking brake.
     */
    void parkingbrakeToggle();
    
    /**
     * Toggles the traction control.
     */
    void tractioncontrolToggle();

    /**
     * Toggles the anti-lock brakes.
     */
    void antilockbrakeToggle();

    /**
     * Toggles the cruise control.
     */
    void cruisecontrolToggle();

    /**
     * Toggles the custom particles.
     */
    void toggleCustomParticles();

    /**
     * Gets the custom particles mode.
     */
    bool getCustomParticleMode();
    
    /**
     * Returns true if a hook of this truck is locked.
     */
    bool isLocked();      
    
    /**
    * Sets a forced cinecam for this actor; This disables camera hotkeys.
    * @param cinecamId Cinecams are numbered from 0, use `getNumCinecams()`; -1 means no cinecam.
    * @param flags Flags are reserved for future use.
    */
    void setForcedCinecam(int cinecamId, int flags);
    
    /**
    * Resets the effect of `setForcedCinecam()`;
    */
    void clearForcedCinecam();
    
    /**
    * Reports the values submitted by `setForcedCinecam()`;
    * @param cinecamId Cinecams are numbered from 0, use `getNumCinecams()`; -1 means no cinecam.
    * @param flags Flags are reserved for future use.
    * @return True if a forced camera was set, False if not.
    */ 
    bool getForcedCinecam(int& inout, int& inout);
    
    /**
    * Reports number of installed cinecams.
    */
    int getNumCinecams() const;

    /**
    * Reports number of installed cameras.
    */
    int getCameraCount() const;

    /**
    * Returns the position node number for the camera at the specified index.
    */
    int getCameraPosNode(int camIndex) const;

    /**
    * Returns the direction node number for the camera at the specified index.
    */
    int getCameraDirNode(int camIndex) const;

    /**
    * Returns the roll node number for the camera at the specified index.
    */
    int getCameraRollNode(int camIndex) const;
    
    //! @}

    /// @name Input engine overrides
    /// @{
    /**
     * Returns the simulated value associated to the given `eventID`.
     * If `eventID` is not simulated, returns the same value as `InputEngineClass.getEventValue()`.
     * @param pure When `true`, the returned input value won't be adjusted for parameters such as deadzone or linearity on joysticks.
     * @param valueSource Indicates the type of input device the event value should be retrieved from.
     */
    float getEventValue(inputEvents eventID, bool pure = false, inputSourceType valueSource = inputSourceType::IST_ANY);

    /**
     * Returns `true` if the given `eventID` is active, `false` otherwise.
     *
     * If the `eventID` is simulated, returns `true` if the value is greater than 0.5.
     */
    bool getEventBoolValue(inputEvents eventID);

    /**
     * Returns `true` if the given input event is active and the bouncing on/off cycle is in 'on' state.
     *
     * If the `eventID` is simulated, it behaves the same way as `getEventBoolValue()`, ignoring the `time` parameter.
     */
    bool getEventBoolValueBounce(inputEvents eventID, float time = 0.2f);

    /**
     * Removes all the event simulated values for the actor.
     */
    void clearEventSimulatedValues();

    /**
     * Returns `true` if the actor simulates the given input event.
     */
    bool hasEventSimulatedValue(inputEvents eventID);

    /**
     * Returns the simulated value of the given input event for the actor, or 0 if the event value is not simulated.
     */
    float getEventSimulatedValue(inputEvents eventID);

    /**
     * Sets a `float` value that simulates the state of the given input event, exclusively for this actor.
     *
     * As soon as an event is associated to a simulated value, functions like `getEventValue()`
     * will ignore the values returned by the input engine and return the simulated value instead.
     *
     * If you want to stop simulating the event value, call `resetEventSimulatedValue()`.
     */
    void setEventSimulatedValue(inputEvents eventID, float value);

    /**
     * Resets the simulated value for the given input event.
     */
    void resetEventSimulatedValue(inputEvents eventID);
    //! @}
    
    /// @name Subsystems
    /// @{
    // PLEASE maintain the same ordering as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'      

    /**
    * Retrieve dashboard manager.
    */
    DashBoardManagerClass @getDashboardManager();
    
    /**
     * Retrieve the waypoint AI object.
     */
    VehicleAIClass @getVehicleAI();

    /**
    * Retrieve engine/transmission simulator.
    */
    EngineClass @getEngine();

    /**
    * @return The amount of aircraft engines defined for this actor.
    */
    int getAircraftEngineCount();

    /**
    * @return The aircraft engine at the specified index, or `null` if the engine does not exist.
    */
    AircraftEngineClass @getAircraftEngine(int index);

    /**
    * @return The turbojet engine at the specified index, or `null` if the engine is not a turbojet or doesn't exist.
    */
    TurbojetClass @getTurbojet(int index);

    /**
    * @return The propeller engine at the specified index, or `null` if the engine is not a propeller or doesn't exist.
    */
    TurbopropClass @getTurboprop(int index);

    /**
    * Retrieves the autopilot system object, or `null` if unavailable.
    */
    AutopilotClass @getAutopilot();

    /**
    * @return The amount of screwprops defined for this actor.
    */
    int getScrewpropCount();

    /**
    * @return The screwprop at the specified index, or `null` if the screwprop doesn't exist.
    */
    ScrewpropClass @getScrewprop(int index);

    //! @}
    
    /// @name Vehicle lights
    /// @{
    // PLEASE maintain the same order as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'
    
    /**
     * Gets the blinking type.
     * @see blinktype
     */
    int getBlinkType();    
    
    /**
     * Sets the blinking type.
     * @see blinktype
     */
    void setBlinkType(int blink);    
    
    /**
     * Returns true if the custom light with the number number is enabled.
     */
    bool getCustomLightVisible(int number);
    
    /**
     * Enables or disables the custom light.
     */
    void setCustomLightVisible(int number, bool visible);  

    /**
     * Gets the mode of the beacon.
     */
    bool getBeaconMode();    
    
    /**
     * Toggles the beacons.
     */
    void beaconsToggle();    
    
    /**
     * Returns true if the brake light is enabled.
     */
    bool getBrakeLightVisible();   

    /**
     * Returns true if the reverse lights are enabled.
     */
    bool getReverseLightVisible();

    /**
     * Counts flares using the given custom light group number (1-10).
     */
    int countCustomLights(int);
    
    /**
     * Counts flares using the given type.
     */
    int countFlaresByType(FlareType);

    /**
     * @return Direction the vehicle is facing (from its camera reference nodes).
     */
    vector3 getDirection();

    /**
     * @return True if the headlights are on.
     */
    bool getHeadlightsVisible();

    /**
     * Switches the headlights.
     */
    void setHeadlightsVisible(bool);

    /**
     * Switches the side lights.
     */
    void setSideLightsVisible(bool);

    
    //! @}
    
    /// @name Dashboard helpers
    /// @{
    // PLEASE maintain the same order as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'

    /**
     * @return Angle of attack [deg] of the 5th wing (the main wing by convention); 0 without wings.
     */
    float getAircraftWingAOA();

    /**
     * @return State of a toggle-prop (animation with event lock) bound to the input event: -1 = none, 0 = off, 1 = on.
     */
    int getPropAnimKeyState(inputEvents);

    /**
     * @return True if the command key (1 - MAX_COMMANDS) moves beams or rotators.
     */
    bool isCommandKeyInUse(int key);

    /**
     * @return Number of command key pairs (as shown in the vehicle info panel).
     */
    int getCommandKeyPairCount();

    /**
     * @return Description of the command key pair.
     */
    string getCommandKeyPairDescription(int index);

    /**
     * @return First command key of the pair (1 - MAX_COMMANDS), -1 if invalid.
     */
    int getCommandKeyPairKey1(int index);

    /**
     * @return Second command key of the pair (1 - MAX_COMMANDS), -1 if invalid.
     */
    int getCommandKeyPairKey2(int index);

    /**
     * @return Number of hooks.
     */
    int getHookCount();

    /**
     * @return Hook group as defined in the truck file; -1 = invalid index.
     */
    int getHookGroup(int index);

    /**
     * @return Node number of the hook (use with `getNodePosition()` or for 'hook_mousenode' of MSG_SIM_ACTOR_LINKING_REQUESTED); -1 = invalid index.
     */
    int getHookNode(int index);

    /**
     * @return 0 = unlocked, 1 = prelock, 2 = locked; -1 = invalid index.
     */
    int getHookLockState(int index);

    /**
     * @return Name of the vehicle the hook is locked to, or an empty string.
     */
    string getHookLockedActorName(int index);

    /**
     * @return True if the speed limiter is active.
     */
    bool getSpeedLimiterEnabled();

    /**
     * @return Speed limit [m/s].
     */
    float getSpeedLimit();

    /**
     * @return Number of beacon props.
     */
    int countBeaconProps();

    /**
     * @return True if the side lights are on.
     */
    bool getSideLightsVisible();

    /**
     * @return True if the high beams are on.
     */
    bool getHighBeamsVisible();

    /**
     * @return True if the fog lights are on.
     */
    bool getFogLightsVisible();

    /**
     * @return Target speed of the cruise control [m/s].
     */
    float getCruiseControlSpeed();

    /**
     * @return Active inter-axle differential: 0 = split, 1 = open, 2 = viscous, 3 = locked; -1 = none.
     */
    int getAxleDiffType();

    /**
     * @return Active inter-wheel differential, same values as getAxleDiffType(); -1 = none.
     */
    int getWheelDiffType();

    /**
     * @return Transfer case: -1 = none; else bit 0 = 4WD, bit 1 = Lo ratio, bit 2 = 2WD/4WD switchable, bit 3 = Hi/Lo switchable.
     */
    int getTransferCaseState();

    /**
     * @return Tyre pressure [psi]; -1 = no adjustable tyre pressure.
     */
    float getTyrePressurePsi();

    /**
     * @return Mileage of the vehicle [m]; vehicles on wheels keep it across sessions (one value per truck file).
     */
    double getOdometerTotal();

    /**
     * @return Trip meter [m]; also kept across sessions.
     */
    double getOdometerUser();

    /**
     * Sets the trip meter to 0.
     */
    void resetOdometerUser();

    //! @}

    /// @name Organizational
    /// @{
    // PLEASE maintain the same order as in 'Actor.h' and 'scripting/bindings/ActorAngelscript.cpp'

    /**
     * Gets the designated name of the truck.
     */
    string getTruckName();
    
    /**
     * Gets the name of the truck definition file.
     */
    string getTruckFileName();    
    
    /**
     * Gets the name of the OGRE resource group where the truck definition file lives. Useful for loading using `GenericDocumentClass`.
     */
    string getTruckFileResourceGroup();      

    /**
     * Gets the name of the loaded section for a truck.
     */
    string getSectionConfig();
    
    /**
     * Gets the unique Actor Instance ID; The same value as provided by `Game2Script::eventCallbackEx()`.
     */
    int getInstanceId();    
    
    //! @}  
};

/// @}    //addtogroup Script2Game
/// @}    //addtogroup ScriptSideAPIs

} //namespace Script2Game
