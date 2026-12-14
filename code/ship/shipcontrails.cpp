/*
 * Copyright (C) Volition, Inc. 1999.  All rights reserved.
 *
 * All source code herein is the property of Volition, Inc. You may not sell 
 * or otherwise commercially exploit the source or things you created based on the 
 * source.
 *
*/



#include "mission/missionparse.h"
#include "ship/ship.h"
#include "ship/shipcontrails.h"



// ----------------------------------------------------------------------------------------------
// CONTRAIL DEFINES/VARS
//

// ----------------------------------------------------------------------------------------------
// CONTRAIL FORWARD DECLARATIONS
//

// if the object is below the limit for contrails
int ct_below_limit(object *objp);

// Goober0500
bool ct_display_contrails(const ship *shipp);

// update active contrails - moving existing ones, adding new ones where necessary
void ct_update_contrails(ship *shipp);

// create new contrails
void ct_create_contrails(ship *shipp);


// update active ABtrails - moving existing ones, adding new ones where necessary
void ct_update_ABtrails(ship *shipp);

// create new ABtrails
void ct_create_ABtrails(ship *shipp);

void ct_ship_process_ABtrails(ship *shipp);

// ----------------------------------------------------------------------------------------------
// CONTRAIL FUNCTIONS
//

// call during level initialization
void ct_level_init()
{	
}

// call during level shutdown
void ct_level_close()
{	
}

// let these trails fade out, and forget them
static void ct_free_trails(SCP_vector<trail*> &trails)
{
	for (auto trailp : trails) {
		if (trailp != nullptr) {
			trail_object_died(trailp);
		}
	}

	trails.clear();
}

// call when a ship is created to initialize its contrail stuff
void ct_ship_create(ship *shipp)
{
	Assert(shipp != NULL);

	shipp->trail_ptr.clear();
	shipp->ABtrail_ptr.clear();


}

// call when a ship is deleted to free up its contrail stuff
void ct_ship_delete(ship *shipp)
{
	Assert(shipp != NULL);
	// free up any contrails this guy may have had
	ct_free_trails(shipp->trail_ptr);
	ct_free_trails(shipp->ABtrail_ptr);
}

// call each frame for processing a ship's contrails
void ct_ship_process(ship *shipp)
{
	// seems like as good a place as any -Bobboau
	ct_ship_process_ABtrails(shipp);

	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);

	object *objp;
	objp = &Objects[shipp->objnum];

	// if this is not a ship, we don't care
	if(objp->type != OBJ_SHIP){
		return;
	}

	Assert(objp->instance >= 0);
	shipp = &Ships[objp->instance];

	// if the class defines no trails, trails aren't enabled, or the object is below the critical limit
	if(Ship_info[shipp->ship_info_index].ct_info.empty() || !ct_display_contrails(shipp) || ct_below_limit(objp)){
		// kill any active trails he has
		ct_free_trails(shipp->trail_ptr);
		return;
	}


	// if the object already has contrails
	if(!shipp->trail_ptr.empty()){
		ct_update_contrails(shipp);
	}
	// otherwise add new ones
	else {
		ct_create_contrails(shipp);
	}
}

// ----------------------------------------------------------------------------------------------
// CONTRAIL FORWARD DEFINITIONS - test stuff
//

// if the object is below the limit for contrails
int ct_below_limit(object *objp)
{
	if (Contrails_use_absolute_speed)
		return objp->phys_info.speed < (float) The_mission.contrail_threshold;
	return objp->phys_info.fspeed < (float) The_mission.contrail_threshold;
}

// update active contrails - moving existing ones, adding new ones where necessary
void ct_update_contrails(ship *shipp)
{
	vec3d v1;
	ship_info *sip;
	object *objp;

	// get object and ship info
	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);
	Assert(shipp->ship_info_index >= 0);
	objp = &Objects[shipp->objnum];
	sip = &Ship_info[shipp->ship_info_index];

	// process each contrail	
	for(size_t idx=0; idx<shipp->trail_ptr.size(); idx++){
		// if this is a valid contrail
			if(shipp->trail_ptr[idx] != NULL){	
				// get the point for the contrail
				vm_vec_unrotate(&v1, &sip->ct_info[idx].pt, &objp->orient);
				vm_vec_add2(&v1, &objp->pos);

				// if the spew stamp has elapsed
				if(trail_stamp_elapsed(shipp->trail_ptr[idx])){	
					trail_add_segment(shipp->trail_ptr[idx], &v1, &objp->orient);
					trail_set_stamp(shipp->trail_ptr[idx]);
				} else {
					trail_set_segment(shipp->trail_ptr[idx], &v1);
				}			
			}
	}
}

// create new contrails
void ct_create_contrails(ship *shipp)
{
#ifdef MULTIPLAYER_BETA_BUILD
	return;
#else

	vec3d v1;
	ship_info *sip;
	object *objp;

	// get object and ship info
	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);
	Assert(shipp->ship_info_index >= 0);
	objp = &Objects[shipp->objnum];
	sip = &Ship_info[shipp->ship_info_index];


	shipp->trail_ptr.assign(sip->ct_info.size(), nullptr);
	bool created = false;

	for(size_t idx=0; idx<sip->ct_info.size(); idx++)
	{
		//if (this is a neb mision and this is a neb trail) or an ABtrail -Bobboau
		shipp->trail_ptr[idx] = trail_create(&sip->ct_info[idx]);	
	
		if(shipp->trail_ptr[idx] != NULL)
		{
			// add the point		
			vm_vec_unrotate(&v1, &sip->ct_info[idx].pt, &objp->orient);
			vm_vec_add2(&v1, &objp->pos);
			trail_add_segment(shipp->trail_ptr[idx], &v1, &objp->orient);
			trail_add_segment(shipp->trail_ptr[idx], &v1, &objp->orient);
			created = true;
		}
	}

	// trail_create makes nothing on a standalone or with weapon extras turned off; try again next frame
	if(!created){
		shipp->trail_ptr.clear();
	}

#endif
}


// call each frame for processing a ship's ABtrails
void ct_ship_process_ABtrails(ship *shipp)
{
	object *objp;
	ship_info* sip;

	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);
	objp = &Objects[shipp->objnum];	
	sip=&Ship_info[shipp->ship_info_index];

	// if this is not a ship, we don't care
	if((objp->type != OBJ_SHIP) || Ships[objp->instance].ab_info.empty()){
		return;
	}

	// if the ship has no afterburner trail bitmap, don't bother with anything
	if (sip->afterburner_trail.bitmap_id < 0)
		return;


	Assert(objp->instance >= 0);
	shipp = &Ships[objp->instance];


	if(!(objp->phys_info.flags & PF_AFTERBURNER_ON)){ //if the after burners aren't on -Bobboau
		ct_free_trails(shipp->ABtrail_ptr);

		//No more abtrails
		return;
	}

	// if the object already has ABtrails
	if(!shipp->ABtrail_ptr.empty()){
		ct_update_ABtrails(shipp);
	}
	// otherwise add new ones
	else {
		ct_create_ABtrails(shipp);
	}

}



// create new ABtrails
void ct_create_ABtrails(ship *shipp)
{
	vec3d v1;
	ship_info *sip;
	object *objp;

	// get object and ship info
	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);
	Assert(shipp->ship_info_index >= 0);
	objp = &Objects[shipp->objnum];
	sip = &Ship_info[shipp->ship_info_index];

	// if the ship has no afterburner trail bitmap, don't bother with anything
	if (sip->afterburner_trail.bitmap_id < 0)
		return;

	if(objp->phys_info.flags & PF_AFTERBURNER_ON){//AB trails-Bobboau

		shipp->ABtrail_ptr.assign(shipp->ab_info.size(), nullptr);
		bool created = false;

		for(size_t idx=0; idx<shipp->ab_info.size(); idx++)
		{
		
			shipp->ABtrail_ptr[idx] = trail_create(&shipp->ab_info[idx]);	
			if(shipp->ABtrail_ptr[idx] != NULL)
			{
				// get the point for the contrail
				vm_vec_unrotate(&v1, &shipp->ab_info[idx].pt, &objp->orient);
				vm_vec_add2(&v1, &objp->pos);
				// if the spew stamp has elapsed
				if(trail_stamp_elapsed(shipp->ABtrail_ptr[idx])){	
					trail_add_segment(shipp->ABtrail_ptr[idx], &v1, &objp->orient);
					trail_set_stamp(shipp->ABtrail_ptr[idx]);
				} else {
					trail_set_segment(shipp->ABtrail_ptr[idx], &v1);
				}
				created = true;
			}
		}

		// as in ct_create_contrails: nothing was made, so try again next frame
		if(!created){
			shipp->ABtrail_ptr.clear();
		}
	}
}

// update active ABtrails - moving existing ones, adding new ones where necessary
void ct_update_ABtrails(ship *shipp)
{
	vec3d v1;
	ship_info *sip;
	object *objp;

	// get object and ship info
	Assert(shipp != NULL);
	Assert(shipp->objnum >= 0);
	Assert(shipp->ship_info_index >= 0);
	objp = &Objects[shipp->objnum];
	sip = &Ship_info[shipp->ship_info_index];

	// if the ship has no afterburner trail bitmap, don't bother with anything
	if (sip->afterburner_trail.bitmap_id < 0)
		return;

	for(size_t idx=0; idx<shipp->ABtrail_ptr.size(); idx++){
		if(objp->phys_info.flags & PF_AFTERBURNER_ON){//ABtrails
			if(shipp->ABtrail_ptr[idx] != NULL){	
				// get the point for the contrail
				vm_vec_unrotate(&v1, &shipp->ab_info[idx].pt, &objp->orient);
				vm_vec_add2(&v1, &objp->pos);

				// if the spew stamp has elapsed
				if(trail_stamp_elapsed(shipp->ABtrail_ptr[idx])){	
					trail_add_segment(shipp->ABtrail_ptr[idx], &v1, &objp->orient);
					trail_set_stamp(shipp->ABtrail_ptr[idx]);
				} else {
					trail_set_segment(shipp->ABtrail_ptr[idx], &v1);
				}			
			}
		}

	}	
}


bool ct_display_contrails(const ship *shipp)
{
	if (Ship_info[shipp->ship_info_index].flags[Ship::Info_Flags::Ship_trails_everywhere])
		return true;

	bool display;

	// normally display trails in a full nebula environment
	display = (The_mission.flags[Mission::Mission_Flags::Fullneb]) ? true : false;

	// toggle according to flag
	if (The_mission.flags[Mission::Mission_Flags::Toggle_ship_trails])
		display = !display;

	return display;
}
