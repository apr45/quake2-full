/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
#include "g_local.h"

/*
=================
check_dodge

This is a support routine used when a client is firing
a non-instant attack weapon.  It checks to see if a
monster's dodge function should be called.
=================
*/
static void check_dodge (edict_t *self, vec3_t start, vec3_t dir, int speed)
{
	vec3_t	end;
	vec3_t	v;
	trace_t	tr;
	float	eta;

	// easy mode only ducks one quarter the time
	if (skill->value == 0)
	{
		if (random() > 0.25)
			return;
	}
	VectorMA (start, 8192, dir, end);
	tr = gi.trace (start, NULL, NULL, end, self, MASK_SHOT);
	if ((tr.ent) && (tr.ent->svflags & SVF_MONSTER) && (tr.ent->health > 0) && (tr.ent->monsterinfo.dodge) && infront(tr.ent, self))
	{
		VectorSubtract (tr.endpos, start, v);
		eta = (VectorLength(v) - tr.ent->maxs[0]) / speed;
		tr.ent->monsterinfo.dodge (tr.ent, self, eta);
	}
}


/*
=================
fire_hit

Used for all impact (hit/punch/slash) attacks
=================
*/
qboolean fire_hit (edict_t *self, vec3_t aim, int damage, int kick)
{
	trace_t		tr;
	vec3_t		forward, right, up;
	vec3_t		v;
	vec3_t		point;
	float		range;
	vec3_t		dir;

	//see if enemy is in range
	VectorSubtract (self->enemy->s.origin, self->s.origin, dir);
	range = VectorLength(dir);
	if (range > aim[0])
		return false;

	if (aim[1] > self->mins[0] && aim[1] < self->maxs[0])
	{
		// the hit is straight on so back the range up to the edge of their bbox
		range -= self->enemy->maxs[0];
	}
	else
	{
		// this is a side hit so adjust the "right" value out to the edge of their bbox
		if (aim[1] < 0)
			aim[1] = self->enemy->mins[0];
		else
			aim[1] = self->enemy->maxs[0];
	}

	VectorMA (self->s.origin, range, dir, point);

	tr = gi.trace (self->s.origin, NULL, NULL, point, self, MASK_SHOT);
	if (tr.fraction < 1)
	{
		if (!tr.ent->takedamage)
			return false;
		// if it will hit any client/monster then hit the one we wanted to hit
		if ((tr.ent->svflags & SVF_MONSTER) || (tr.ent->client))
			tr.ent = self->enemy;
	}

	AngleVectors(self->s.angles, forward, right, up);
	VectorMA (self->s.origin, range, forward, point);
	VectorMA (point, aim[1], right, point);
	VectorMA (point, aim[2], up, point);
	VectorSubtract (point, self->enemy->s.origin, dir);

	// do the damage
	T_Damage (tr.ent, self, self, dir, point, vec3_origin, damage, kick/2, DAMAGE_NO_KNOCKBACK, MOD_HIT);

	if (!(tr.ent->svflags & SVF_MONSTER) && (!tr.ent->client))
		return false;

	// do our special form of knockback here
	VectorMA (self->enemy->absmin, 0.5, self->enemy->size, v);
	VectorSubtract (v, point, v);
	VectorNormalize (v);
	VectorMA (self->enemy->velocity, kick, v, self->enemy->velocity);
	if (self->enemy->velocity[2] > 0)
		self->enemy->groundentity = NULL;
	return true;
}


/*
=================
fire_lead

This is an internal support routine used for bullet/pellet based weapons.
=================
*/
static void fire_lead (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick, int te_impact, int hspread, int vspread, int mod)
{
	trace_t		tr;
	vec3_t		dir;
	vec3_t		forward, right, up;
	vec3_t		end;
	float		r;
	float		u;
	vec3_t		water_start;
	qboolean	water = false;
	int			content_mask = MASK_SHOT | MASK_WATER;

	tr = gi.trace (self->s.origin, NULL, NULL, start, self, MASK_SHOT);
	if (!(tr.fraction < 1.0))
	{
		vectoangles (aimdir, dir);
		AngleVectors (dir, forward, right, up);

		r = crandom()*hspread;
		u = crandom()*vspread;
		VectorMA (start, 8192, forward, end);
		VectorMA (end, r, right, end);
		VectorMA (end, u, up, end);

		if (gi.pointcontents (start) & MASK_WATER)
		{
			water = true;
			VectorCopy (start, water_start);
			content_mask &= ~MASK_WATER;
		}

		tr = gi.trace (start, NULL, NULL, end, self, content_mask);

		// see if we hit water
		if (tr.contents & MASK_WATER)
		{
			int		color;

			water = true;
			VectorCopy (tr.endpos, water_start);

			if (!VectorCompare (start, tr.endpos))
			{
				if (tr.contents & CONTENTS_WATER)
				{
					if (strcmp(tr.surface->name, "*brwater") == 0)
						color = SPLASH_BROWN_WATER;
					else
						color = SPLASH_BLUE_WATER;
				}
				else if (tr.contents & CONTENTS_SLIME)
					color = SPLASH_SLIME;
				else if (tr.contents & CONTENTS_LAVA)
					color = SPLASH_LAVA;
				else
					color = SPLASH_UNKNOWN;

				if (color != SPLASH_UNKNOWN)
				{
					gi.WriteByte (svc_temp_entity);
					gi.WriteByte (TE_SPLASH);
					gi.WriteByte (8);
					gi.WritePosition (tr.endpos);
					gi.WriteDir (tr.plane.normal);
					gi.WriteByte (color);
					gi.multicast (tr.endpos, MULTICAST_PVS);
				}

				// change bullet's course when it enters water
				VectorSubtract (end, start, dir);
				vectoangles (dir, dir);
				AngleVectors (dir, forward, right, up);
				r = crandom()*hspread*2;
				u = crandom()*vspread*2;
				VectorMA (water_start, 8192, forward, end);
				VectorMA (end, r, right, end);
				VectorMA (end, u, up, end);
			}

			// re-trace ignoring water this time
			tr = gi.trace (water_start, NULL, NULL, end, self, MASK_SHOT);
		}
	}

	// send gun puff / flash
	if (!((tr.surface) && (tr.surface->flags & SURF_SKY)))
	{
		if (tr.fraction < 1.0)
		{
			if (tr.ent->takedamage)
			{
				T_Damage (tr.ent, self, self, aimdir, tr.endpos, tr.plane.normal, damage, kick, DAMAGE_BULLET, mod);
			}
			else
			{
				if (strncmp (tr.surface->name, "sky", 3) != 0)
				{
					gi.WriteByte (svc_temp_entity);
					gi.WriteByte (te_impact);
					gi.WritePosition (tr.endpos);
					gi.WriteDir (tr.plane.normal);
					gi.multicast (tr.endpos, MULTICAST_PVS);

					if (self->client)
						PlayerNoise(self, tr.endpos, PNOISE_IMPACT);
				}
			}
		}
	}

	// if went through water, determine where the end and make a bubble trail
	if (water)
	{
		vec3_t	pos;

		VectorSubtract (tr.endpos, water_start, dir);
		VectorNormalize (dir);
		VectorMA (tr.endpos, -2, dir, pos);
		if (gi.pointcontents (pos) & MASK_WATER)
			VectorCopy (pos, tr.endpos);
		else
			tr = gi.trace (pos, NULL, NULL, water_start, tr.ent, MASK_WATER);

		VectorAdd (water_start, tr.endpos, pos);
		VectorScale (pos, 0.5, pos);

		gi.WriteByte (svc_temp_entity);
		gi.WriteByte (TE_BUBBLETRAIL);
		gi.WritePosition (water_start);
		gi.WritePosition (tr.endpos);
		gi.multicast (pos, MULTICAST_PVS);
	}
}


/*
=================
fire_bullet

Fires a single round.  Used for machinegun and chaingun.  Would be fine for
pistols, rifles, etc....
=================
*/
void fire_bullet (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick, int hspread, int vspread, int mod)
{
	fire_lead (self, start, aimdir, damage, kick, TE_GUNSHOT, hspread, vspread, mod);
}


/*
=================
fire_shotgun

Shoots shotgun pellets.  Used by shotgun and super shotgun.
=================
*/
void fire_shotgun (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick, int hspread, int vspread, int count, int mod)
{
	int		i;

	for (i = 0; i < count; i++)
		fire_lead (self, start, aimdir, damage, kick, TE_SHOTGUN, hspread, vspread, mod);
}


/*
=================
fire_blaster

Fires a single blaster bolt.  Used by the blaster and hyper blaster.
=================
*/
void blaster_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	int		mod;
	edict_t* monster = NULL;
	gitem_t *item = FindItemByClassname("prop_confettipopper");
	gitem_t* chatty = FindItemByClassname("prop_chatty");
	qboolean hitMonster = false;

	if (other == self->owner)
		return;

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict (self);
		return;
	}

	if (self->owner->client)
		PlayerNoise(self->owner, self->s.origin, PNOISE_IMPACT);

	if (other->takedamage)
	{
		if (self->spawnflags & 1)
			mod = MOD_HYPERBLASTER;
		else
			mod = MOD_BLASTER;

		if (item->tag == CONFETTI_ENABLE) {
			while ((monster = findradius(monster, self->s.origin, 100)) != NULL) {
				if (monster == self)
					continue;

				if (monster == self->owner)
					continue;

				if (!monster->takedamage)
					continue;

				if (!(monster->svflags & SVF_MONSTER) && (!monster->client) && (strcmp(monster->classname, "misc_explobox") != 0))
					continue;

				if (monster->health == NULL || monster->health <= 0)
					continue;

				T_Damage(monster, self, self->owner, self->velocity, self->s.origin, plane->normal, self->dmg, 1000, DAMAGE_ENERGY, mod);
			}
		}
		else {
			T_Damage(other, self, self->owner, self->velocity, self->s.origin, plane->normal, self->dmg, 1, DAMAGE_ENERGY, mod);
		}

		/*
		if (hitMonster == false && (chatty->tag != NULL && chatty->tag == CHATTY_ENABLE)) {
			Chatty_Weapon(self, other, self->owner, false);
			hitMonster = true;
		}
		*/
	}
	else
	{
		if (item->tag == CONFETTI_ENABLE) {
			while ((monster = findradius(monster, self->s.origin, 100)) != NULL) {
				if (monster == self)
					continue;

				if (monster == self->owner)
					continue;

				if (!monster->takedamage)
					continue;

				if (!(monster->svflags & SVF_MONSTER) && (!monster->client) && (strcmp(monster->classname, "misc_explobox") != 0))
					continue;

				if (monster->health == NULL || monster->health <= 0)
					continue;

				T_Damage(monster, self, self->owner, self->velocity, self->s.origin, plane->normal, self->dmg, 1000, DAMAGE_ENERGY, mod);
			}
		}

		gi.WriteByte(svc_temp_entity);

		if (item->tag == CONFETTI_ENABLE) {
			gi.WriteByte(TE_LASER_SPARKS);
			gi.WriteByte(50);
			gi.WritePosition(self->s.origin);
			gi.WriteDir(plane->normal);
			gi.WriteByte(self->s.skinnum);
		}
		else {
			gi.WriteByte(TE_BLASTER);
			gi.WritePosition(self->s.origin);
			if (!plane)
				gi.WriteDir (vec3_origin);
			else
				gi.WriteDir(plane->normal);
		}
		gi.multicast (self->s.origin, MULTICAST_PVS);

		/*
		if (hitMonster == false && (chatty->tag != NULL && chatty->tag == CHATTY_ENABLE)) {
			Chatty_Weapon(self, other, self->owner, false);
		}
		*/
	}

	/*
	if (item->tag == CONFETTI_ENABLE) {
		vec3_t *dir = self->velocity;
		vec3_t	knockback;

		VectorNormalize(dir);
		VectorScale(dir, 1600.0 * 10 / 50, knockback);
		VectorAdd(other->velocity, knockback, other->velocity);
	}
	*/

	G_FreeEdict (self);
}

void fire_blaster (edict_t *self, vec3_t start, vec3_t dir, int damage, int speed, int effect, qboolean hyper)
{
	edict_t	*bolt;
	trace_t	tr;

	VectorNormalize (dir);

	bolt = G_Spawn();
	bolt->svflags = SVF_DEADMONSTER;
	// yes, I know it looks weird that projectiles are deadmonsters
	// what this means is that when prediction is used against the object
	// (blaster/hyperblaster shots), the player won't be solid clipped against
	// the object.  Right now trying to run into a firing hyperblaster
	// is very jerky since you are predicted 'against' the shots.
	VectorCopy (start, bolt->s.origin);
	VectorCopy (start, bolt->s.old_origin);
	vectoangles (dir, bolt->s.angles);
	VectorScale (dir, speed, bolt->velocity);
	bolt->movetype = MOVETYPE_FLYMISSILE;
	bolt->clipmask = MASK_SHOT;
	bolt->solid = SOLID_BBOX;
	bolt->s.effects |= effect;
	VectorClear (bolt->mins);
	VectorClear (bolt->maxs);

	gitem_t* item = FindItemByClassname("prop_confettipopper");
	if (!item->tag || item->tag != CONFETTI_ENABLE)
		bolt->s.modelindex = gi.modelindex ("models/objects/laser/tris.md2");
	else
		bolt->s.modelindex = gi.modelindex("models/objects/flash/tris.md2");

	bolt->s.sound = gi.soundindex ("misc/lasfly.wav");
	bolt->owner = self;
	bolt->touch = blaster_touch;
	bolt->nextthink = level.time + 2;
	bolt->think = G_FreeEdict;
	bolt->dmg = damage;
	bolt->classname = "bolt";

	if (self->confettiColor == 1) {
		bolt->s.skinnum = 0xf2;
		self->confettiColor++;
	}
	else if (self->confettiColor == 2) {
		bolt->s.skinnum = 0x72;
		self->confettiColor++;
	}
	else {
		bolt->s.skinnum = 0xDC;
	}

	if (hyper)
		bolt->spawnflags = 1;
	gi.linkentity (bolt);

	if (self->client)
		check_dodge (self, bolt->s.origin, dir, speed);

	tr = gi.trace (self->s.origin, NULL, NULL, bolt->s.origin, bolt, MASK_SHOT);
	if (tr.fraction < 1.0)
	{
		VectorMA (bolt->s.origin, -10, dir, bolt->s.origin);
		bolt->touch (bolt, tr.ent, NULL, NULL);
	}
}	


/*
=================
fire_grenade
=================
*/
static void Grenade_Explode (edict_t *ent)
{
	vec3_t		origin;
	int			mod;
	gitem_t		*popcorn = FindItemByClassname("item_popcorn");
	gitem_t* item = FindItemByClassname("prop_chatty");
	qboolean hitMonster = false;

	if (ent->owner->client)
		PlayerNoise(ent->owner, ent->s.origin, PNOISE_IMPACT);

	//FIXME: if we are onground then raise our Z just a bit since we are a point?
	if (ent->enemy)
	{
		if (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "candy_apple") == 0) {
			if (ent->enemy->isSlowDown == NULL || !ent->enemy->isSlowDown) {
				gi.dprintf("CLOWN SLOWED DOWN BY THE STICKINESS OF THE CANDY APPLE\n");
				ent->enemy->isSlowDown = true;
				ent->enemy->stickyTimer = level.time + 10;
			}
			else
				gi.dprintf("CLOWN ALREADY SLOWED DOWN\n");
		}
		else if (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "pie") == 0) {
			if (!ent->enemy->isMelting) {
				ent->enemy->pieDamage = 5;

				ent->enemy->pie = ent;
				ent->enemy->owner = ent->owner;

				ent->owner->client->pie_framenum = level.framenum + 100;
				ent->owner->client->isTimerOn = true;

				ent->enemy->isMelting = true;

				gi.dprintf("CLOWN MELTING\n");
			}
			else
				ent->enemy->pieDamage += 0.1;
		}
		else if (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "popcorn") == 0) {
			if (popcorn->info == TARGET_DISABLE) {
				ent->owner->client->targetFound = true;
				ent->owner->client->monsterTarget = ent->enemy;
				ent->enemy->targetFound = true;
				popcorn->info = TARGET_ENABLE;
			}
			else {
				gi.dprintf("TARGET ALREADY SELECTED\n");
			}
		}
		else if (Q_stricmp(ent->classname, "egg") == 0) {
			ent->owner->client->egg_framenum = level.framenum + 70;
			ent->owner->client->flashbang = 1.0;
			G_FreeEdict(ent);
			return;
		}
		else if ((Q_stricmp(ent->classname, "snowcone") != 0)) {
			float	points;
			vec3_t	v;
			vec3_t	dir;

			VectorAdd(ent->enemy->mins, ent->enemy->maxs, v);
			VectorMA(ent->enemy->s.origin, 0.5, v, v);
			VectorSubtract(ent->s.origin, v, v);
			points = ent->dmg - 0.5 * VectorLength(v);
			VectorSubtract(ent->enemy->s.origin, ent->s.origin, dir);
			if (ent->spawnflags & 1)
				mod = MOD_HANDGRENADE;
			else
				mod = MOD_GRENADE;
			T_Damage(ent->enemy, ent, ent->owner, dir, ent->s.origin, vec3_origin, (int)points, (int)points, DAMAGE_RADIUS, mod);

			/*
			if (hitMonster == false && (item->tag != NULL && item->tag == CHATTY_ENABLE)) {
				Chatty_Weapon(ent, ent->enemy, ent->owner, false);
				hitMonster = true;
			}
			*/
		}
	}

	if ((Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "candy_apple") != 0) || (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "pie") != 0) || (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "popcorn") != 0)) {
		if (Q_stricmp(ent->classname, "snowcone") != 0) {
			if (ent->spawnflags & 2)
				mod = MOD_HELD_GRENADE;
			else if (ent->spawnflags & 1)
				mod = MOD_HG_SPLASH;
			else
				mod = MOD_G_SPLASH;
			T_RadiusDamage(ent, ent->owner, ent->dmg, ent->enemy, ent->dmg_radius, mod);
		}
	}

	if ((Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "popcorn") != 0) || (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "candy_apple") != 0)) {
		if (Q_stricmp(ent->classname, "snowcone") != 0) {
			VectorMA(ent->s.origin, -0.02, ent->velocity, origin);
			gi.WriteByte(svc_temp_entity);
			if (ent->waterlevel)
			{
				if (ent->groundentity)
					gi.WriteByte(TE_GRENADE_EXPLOSION_WATER);
				else
					gi.WriteByte(TE_ROCKET_EXPLOSION_WATER);
			}
			else
			{
				if ((Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "pie") == 0)) {
					//ent->s.modelindex = gi.modelindex("sprites/s_bfg3.sp2");
					gi.WriteByte(TE_BFG_BIGEXPLOSION);
				}
				else {
					if (ent->groundentity)
						gi.WriteByte(TE_GRENADE_EXPLOSION);
					else
						gi.WriteByte(TE_ROCKET_EXPLOSION);
				}
			}
			gi.WritePosition(origin);
			gi.multicast(ent->s.origin, MULTICAST_PHS);
			/*
			if (hitMonster == false && (item->tag != NULL && item->tag == CHATTY_ENABLE)) {
				Chatty_Weapon(ent, ent->enemy, ent->owner, true);
			}
			*/
		}
	}

	G_FreeEdict (ent);
}

static void Egg_Touch (edict_t* ent, edict_t* other, cplane_t* plane, csurface_t* surf) {
	/*
	if (!ent || !other->client) {
		gi.dprintf("NULL POINTER AT EGG_TOUCH FUNCTION\n");
		return;
	}
	*/

	if (other->client) {
		gi.AddCommandString("give egg\n");
		gi.AddCommandString("use egg\n");

		G_FreeEdict(ent);
	}
}

static void Grenade_Touch (edict_t *ent, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	if (other == ent->owner)
		return;

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict (ent);
		return;
	}

	if (!other->takedamage)
	{
		if (ent->spawnflags & 1)
		{
			if (random() > 0.5)
				gi.sound (ent, CHAN_VOICE, gi.soundindex ("weapons/hgrenb1a.wav"), 1, ATTN_NORM, 0);
			else
				gi.sound (ent, CHAN_VOICE, gi.soundindex ("weapons/hgrenb2a.wav"), 1, ATTN_NORM, 0);
		}
		else
		{
			gi.sound (ent, CHAN_VOICE, gi.soundindex ("weapons/grenlb1b.wav"), 1, ATTN_NORM, 0);
		}

		if (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "egg") == 0) {
			float randNum = random();

			if (randNum > 0.6) {
				ent->owner->client->egg_framenum = level.framenum + 70;
				ent->owner->client->flashbang = 1.0;
			}
			else {
				edict_t* egg;
				egg = G_Spawn();
				VectorCopy(ent->s.origin, egg->s.origin);
				egg->classname = "egg";
				egg->movetype = MOVETYPE_TOSS;
				egg->clipmask = MASK_SHOT;
				egg->solid = SOLID_BBOX;
				egg->s.modelindex = gi.modelindex("models/objects/grenade/tris.md2");
				egg->touch = Egg_Touch;
				gi.linkentity(egg);
			}

			G_FreeEdict(ent);
			return;
		}
		else if (Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "pie") == 0 || Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "popcorn") == 0 || Q_stricmp(ent->owner->client->pers.weapon->pickup_name, "candy_apple") == 0) {
			G_FreeEdict(ent);
			return;
		} else
			return;
	}

	ent->enemy = other;
	Grenade_Explode(ent);
}

// freeze enemies around snow cone
static void Grenade_Freeze (edict_t *ent) {
	edict_t *monster = NULL;

	while ((monster = findradius(monster, ent->s.origin, 200)) != NULL) {
		if (monster == ent)
			continue;

		if (monster == ent->owner)
			continue;

		if (!monster->takedamage)
			continue;

		if (!(monster->svflags & SVF_MONSTER) && (!monster->client) && (strcmp(monster->classname, "misc_explobox") != 0))
			continue;

		if (monster->health == NULL || monster->health <= 0) 
			continue;
		
		/*
		if (monster->monsterinfo.aiflags & AI_PLUSH) {
			continue;
		}

		monster->plush = ent;
		*/

		monster->monsterinfo.aiflags = AI_SNOWCONE;
		monster->enemy = ent;
		FoundTarget(monster);

	}

	if (level.time >= ent->delay) {
		Grenade_Explode(ent);
	}

	ent->nextthink = level.time + FRAMETIME;
}

void fire_grenade (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int speed, float timer, float damage_radius)
{
	edict_t	*grenade;
	vec3_t	dir;
	vec3_t	forward, right, up;

	vectoangles (aimdir, dir);
	AngleVectors (dir, forward, right, up);

	grenade = G_Spawn();
	VectorCopy (start, grenade->s.origin);
	VectorScale (aimdir, speed, grenade->velocity);
	VectorMA (grenade->velocity, 200 + crandom() * 10.0, up, grenade->velocity);
	VectorMA (grenade->velocity, crandom() * 10.0, right, grenade->velocity);
	VectorSet (grenade->avelocity, 300, 300, 300);
	grenade->movetype = MOVETYPE_BOUNCE;
	grenade->clipmask = MASK_SHOT;
	grenade->solid = SOLID_BBOX;
	grenade->s.effects |= EF_GRENADE;
	VectorClear (grenade->mins);
	VectorClear (grenade->maxs);
	grenade->s.modelindex = gi.modelindex ("models/objects/grenade/tris.md2");
	grenade->owner = self;
	grenade->touch = Grenade_Touch;
	grenade->nextthink = level.time + timer;
	grenade->think = Grenade_Explode;
	grenade->dmg = damage;
	grenade->dmg_radius = damage_radius;
	grenade->classname = "grenade";

	gi.linkentity (grenade);
}

void fire_grenade2 (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int speed, float timer, float damage_radius, qboolean held)
{
	edict_t	*grenade;
	vec3_t	dir;
	vec3_t	forward, right, up;

	vectoangles (aimdir, dir);
	AngleVectors (dir, forward, right, up);

	grenade = G_Spawn();
	VectorCopy (start, grenade->s.origin);
	VectorScale (aimdir, speed, grenade->velocity);
	VectorMA (grenade->velocity, 200 + crandom() * 10.0, up, grenade->velocity);
	VectorMA (grenade->velocity, crandom() * 10.0, right, grenade->velocity);
	VectorSet (grenade->avelocity, 300, 300, 300);

	if (((Q_stricmp(self->client->pers.weapon->pickup_name, "egg") == 0)) || (Q_stricmp(self->client->pers.weapon->pickup_name, "pie"))) {
		grenade->movetype = MOVETYPE_TOSS;
	}
	else {
		grenade->movetype = MOVETYPE_BOUNCE;
	}

	grenade->clipmask = MASK_SHOT;
	grenade->solid = SOLID_BBOX;
	grenade->s.effects |= EF_GRENADE;
	VectorClear(grenade->mins);
	VectorClear(grenade->maxs);

	if (Q_stricmp(self->client->pers.weapon->pickup_name, "pie") == 0) {
		grenade->s.modelindex = gi.modelindex("sprites/s_bfg1.sp2");
	}
	else {
		grenade->s.modelindex = gi.modelindex("models/objects/grenade2/tris.md2");
	}

	grenade->owner = self;
	grenade->touch = Grenade_Touch;
	grenade->nextthink = level.time + timer;

	if (Q_stricmp(self->client->pers.weapon->pickup_name, "snow_cone") == 0) {
		grenade->delay = level.time + 10.0f;
		grenade->think = Grenade_Freeze;
	}
	else 
		grenade->think = Grenade_Explode;

	grenade->dmg = damage;

	grenade->dmg_radius = damage_radius;

	if (Q_stricmp(self->client->pers.weapon->pickup_name, "snow_cone") == 0) {
		gi.dprintf("CLOWNS NEARBY ARE FROZEN FOR 10 SECONDS");
		grenade->classname = "snowcone";
	}
	else if (Q_stricmp(self->client->pers.weapon->pickup_name, "egg") == 0) {
		grenade->classname = "egg";
	}
	else
		grenade->classname = "hgrenade";

	if (held)
		grenade->spawnflags = 3;
	else
		grenade->spawnflags = 1;
	grenade->s.sound = gi.soundindex("weapons/hgrenc1b.wav");
	if (timer <= 0.0)
		Grenade_Explode (grenade);
	else
	{
		gi.sound (self, CHAN_WEAPON, gi.soundindex ("weapons/hgrent1a.wav"), 1, ATTN_NORM, 0);
		gi.linkentity (grenade);
	}
}


/*
=================
fire_rocket
=================
*/
void Rocket_Think (edict_t *self) {
	/*
	gitem_t* popcorn = FindItemByClassname("item_popcorn");
	edict_t *monster = NULL; 

	if (!self) {
		gi.dprintf("NULL POINTER AT ROCKET_THINK FUNCTION");
		return;
	}

	
	if (popcorn->info == TARGET_ENABLE) {
		while (((monster = findradius(monster, self->s.origin, 5000)) != NULL) && (!self->targetFound)) {
			if ((monster->svflags & SVF_MONSTER) && monster->health > 0 && monster->targetFound == true) {
				self->enemy = monster;
				break;
			}
		}

		if (self->enemy != NULL) {
			vec3_t distanceToEnemy;
			VectorSubtract(self->enemy->s.origin, self->s.origin, distanceToEnemy);
			float speed = VectorLength(self->velocity) * 0.01;
			VectorScale(distanceToEnemy, speed, distanceToEnemy);
			vectoangles(distanceToEnemy, self->s.angles);
			VectorAdd(self->velocity, distanceToEnemy, self->velocity);
		}
	}
	*/

	self->nextthink = level.time + 0.1;
}

void rocket_touch (edict_t *ent, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	gitem_t* item = FindItemByClassname("prop_chatty");
	qboolean hitMonster = false;

	vec3_t		origin;
	int			n;

	if (!item) {
		gi.dprintf("NULL POINTER AT ROCKET_TOUCH FUNCTION\n");
		return;
	}

	if (other == ent->owner)
		return;

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict (ent);
		return;
	}

	if (ent->owner->client)
		PlayerNoise(ent->owner, ent->s.origin, PNOISE_IMPACT);

	// calculate position for the explosion entity
	VectorMA (ent->s.origin, -0.02, ent->velocity, origin);

	if (other->takedamage)
	{
		T_Damage (other, ent, ent->owner, ent->velocity, ent->s.origin, plane->normal, ent->dmg, 0, 0, MOD_ROCKET);
		if (item->tag != NULL && item->tag == CHATTY_ENABLE) {
			Chatty_Weapon(ent, other, ent->owner, false);
			hitMonster = true;
		}
	}
	else
	{
		// don't throw any debris in net games
		if (!deathmatch->value && !coop->value)
		{
			if ((surf) && !(surf->flags & (SURF_WARP|SURF_TRANS33|SURF_TRANS66|SURF_FLOWING)))
			{
				n = rand() % 5;
				while(n--)
					ThrowDebris (ent, "models/objects/debris2/tris.md2", 2, ent->s.origin);
			}
		}
	}

	//T_RadiusDamage(ent, ent->owner, ent->radius_dmg, other, ent->dmg_radius, MOD_R_SPLASH);

	if (hitMonster == false && (item->tag != NULL && item->tag == CHATTY_ENABLE)) {
		Chatty_Weapon(ent, other, ent->owner, true);
	}

	gi.WriteByte (svc_temp_entity);
	if (ent->waterlevel)
		gi.WriteByte (TE_ROCKET_EXPLOSION_WATER);
	else
		gi.WriteByte (TE_ROCKET_EXPLOSION);
	gi.WritePosition (origin);
	gi.multicast (ent->s.origin, MULTICAST_PHS);

	/*
	// sets random directions for generades
		vec3_t dir1;
		vec3_t dir2;
		for (int i = 0; i < 3; i++) {
			float randNum = 10 * crandom();
			dir1[i] = (randNum < 0) ? (randNum * -1) : randNum;

			randNum = 10 * crandom();
			dir2[i] = (randNum < 0) ? (randNum * -1) : randNum;
		}

	// fire grenades after rocket explodes
		fire_grenade(ent->owner, ent->s.origin, dir1, 150, 200, 1, 850);
		fire_grenade(ent->owner, ent->s.origin, dir2, 150, 200, 1, 850);
	*/

	G_FreeEdict (ent);
}

void fire_rocket (edict_t *self, vec3_t start, vec3_t dir, int damage, int speed, float damage_radius, int radius_damage)
{
	edict_t	*rocket;

	rocket = G_Spawn();
	VectorCopy (start, rocket->s.origin);
	VectorCopy (dir, rocket->movedir);
	vectoangles (dir, rocket->s.angles);
	VectorScale (dir, speed, rocket->velocity);
	rocket->movetype = MOVETYPE_FLYMISSILE;
	rocket->clipmask = MASK_SHOT;
	rocket->solid = SOLID_BBOX;
	rocket->s.effects |= EF_ROCKET;
	VectorClear (rocket->mins);
	VectorClear (rocket->maxs);
	rocket->s.modelindex = gi.modelindex ("models/objects/rocket/tris.md2");
	rocket->owner = self;
	rocket->touch = rocket_touch;
	rocket->targetFound = false;
	rocket->nextthink = level.time + FRAMETIME; //8000/speed;
	rocket->think = Rocket_Think;
	rocket->dmg = damage;
	rocket->radius_dmg = radius_damage;
	rocket->dmg_radius = damage_radius;
	rocket->s.sound = gi.soundindex ("weapons/rockfly.wav");
	rocket->classname = "rocket";

	if (self->client)
		check_dodge (self, rocket->s.origin, dir, speed);

	gi.linkentity (rocket);
}


/*
=================
fire_rail
=================
*/
void fire_rail (edict_t *self, vec3_t start, vec3_t aimdir, int damage, int kick)
{
	vec3_t		from;
	vec3_t		end;
	trace_t		tr;
	edict_t		*ignore;
	int			mask;
	qboolean	water;

	VectorMA (start, 8192, aimdir, end);
	VectorCopy (start, from);
	ignore = self;
	water = false;
	mask = MASK_SHOT|CONTENTS_SLIME|CONTENTS_LAVA;
	while (ignore)
	{
		tr = gi.trace (from, NULL, NULL, end, ignore, mask);

		if (tr.contents & (CONTENTS_SLIME|CONTENTS_LAVA))
		{
			mask &= ~(CONTENTS_SLIME|CONTENTS_LAVA);
			water = true;
		}
		else
		{
			if ((tr.ent->svflags & SVF_MONSTER) || (tr.ent->client))
				ignore = tr.ent;
			else
				ignore = NULL;

			if ((tr.ent != self) && (tr.ent->takedamage))
				T_Damage (tr.ent, self, self, aimdir, tr.endpos, tr.plane.normal, damage, kick, 0, MOD_RAILGUN);
		}

		VectorCopy (tr.endpos, from);
	}

	// send gun puff / flash
	gi.WriteByte (svc_temp_entity);
	gi.WriteByte (TE_RAILTRAIL);
	gi.WritePosition (start);
	gi.WritePosition (tr.endpos);
	gi.multicast (self->s.origin, MULTICAST_PHS);
//	gi.multicast (start, MULTICAST_PHS);
	if (water)
	{
		gi.WriteByte (svc_temp_entity);
		gi.WriteByte (TE_RAILTRAIL);
		gi.WritePosition (start);
		gi.WritePosition (tr.endpos);
		gi.multicast (tr.endpos, MULTICAST_PHS);
	}

	if (self->client)
		PlayerNoise(self, tr.endpos, PNOISE_IMPACT);
}


/*
=================
fire_bfg
=================
*/
int exploded;

void bfg_explode (edict_t *self)
{
	edict_t	*ent;
	float	points;
	vec3_t	v;
	float	dist;

	if (self->s.frame == 0)
	{
		// the BFG effect
		ent = NULL;
		while ((ent = findradius(ent, self->s.origin, self->dmg_radius)) != NULL)
		{
			if (!ent->takedamage)
				continue;
			if (ent == self->owner)
				continue;
			if (!CanDamage (ent, self))
				continue;
			if (!CanDamage (ent, self->owner))
				continue;

			VectorAdd (ent->mins, ent->maxs, v);
			VectorMA (ent->s.origin, 0.5, v, v);
			VectorSubtract (self->s.origin, v, v);
			dist = VectorLength(v);
			points = self->radius_dmg * (1.0 - sqrt(dist/self->dmg_radius));
			if (ent == self->owner)
				points = points * 0.5;

			gi.WriteByte (svc_temp_entity);
			gi.WriteByte (TE_BFG_EXPLOSION);
			gi.WritePosition (ent->s.origin);
			gi.multicast (ent->s.origin, MULTICAST_PHS);
			//T_Damage (ent, self, self->owner, self->velocity, ent->s.origin, vec3_origin, (int)points, 0, DAMAGE_ENERGY, MOD_BFG_EFFECT);
		}
	}

	self->nextthink = level.time + FRAMETIME;
	self->s.frame++;
	if (self->s.frame == 5)
		self->think = G_FreeEdict;

	 
	/*
	if (exploded == 1) {
		// sets random directions for generades
		vec3_t dir1;
		vec3_t dir2;
		for (int i = 0; i < 3; i++) {
			float randNum = 10 * crandom();
			dir1[i] = (randNum < 0) ? (randNum * -1) : randNum;

			randNum = 10 * crandom();
			dir2[i] = (randNum < 0) ? (randNum * -1) : randNum;
		}

		// fire grenades after rocket explodes
		fire_grenade(self->owner, self->s.origin, dir1, 150, 200, 1, 850);
		fire_grenade(self->owner, self->s.origin, dir2, 150, 200, 1, 850);

		exploded = 0;
	}
	*/
}

void bfg_touch (edict_t *self, edict_t *other, cplane_t *plane, csurface_t *surf)
{
	gitem_t* item = FindItemByClassname("prop_chatty");
	qboolean hitMonster = false;

	if (other == self->owner)
		return;

	if (surf && (surf->flags & SURF_SKY))
	{
		G_FreeEdict (self);
		return;
	}

	if (self->owner->client)
		PlayerNoise(self->owner, self->s.origin, PNOISE_IMPACT);

	// core explosion - prevents firing it into the wall/floor
	if (other->takedamage) {
		other->dissolveDamage = 15;

		other->owner = self->owner;

		other->isCoccooned = true;

		other->monsterinfo.pausetime = level.time + 5.0f;

		gi.dprintf("CLOWN COCCOONED\n");

		if (hitMonster == false && (item->tag != NULL && item->tag == CHATTY_ENABLE)) {
			Chatty_Weapon(self, other, self->owner, false);
			hitMonster = true;
		}
	}
		/*if (Q_stricmp(self->owner->client->pers.weapon->pickup_name, "raygun") == 0) {
			
		}
		else 
			T_Damage(other, self, self->owner, self->velocity, self->s.origin, plane->normal, 200, 0, 0, MOD_BFG_BLAST);
		*/
	
	//T_RadiusDamage(self, self->owner, 200, other, 100, MOD_BFG_BLAST);
	T_RadiusDamage(self, self->owner, 0, other, 100, MOD_BFG_BLAST);

	if (hitMonster == false && (item->tag != NULL && item->tag == CHATTY_ENABLE)) {
		Chatty_Weapon(self, other, self->owner, true);
	}

	gi.sound (self, CHAN_VOICE, gi.soundindex ("weapons/bfg__x1b.wav"), 1, ATTN_NORM, 0);
	self->solid = SOLID_NOT;
	self->touch = NULL;
	VectorMA (self->s.origin, -1 * FRAMETIME, self->velocity, self->s.origin);
	VectorClear (self->velocity);
	self->s.modelindex = gi.modelindex ("sprites/s_bfg3.sp2");
	self->s.frame = 0;
	self->s.sound = 0;
	self->s.effects &= ~EF_ANIM_ALLFAST;
	self->think = bfg_explode;
	self->nextthink = level.time + FRAMETIME;
	self->enemy = other;

	gi.WriteByte (svc_temp_entity);
	gi.WriteByte (TE_BFG_BIGEXPLOSION);
	gi.WritePosition (self->s.origin);
	gi.multicast (self->s.origin, MULTICAST_PVS);
}

void bfg_think (edict_t *self)
{
	edict_t	*ent;
	edict_t	*ignore;
	vec3_t	point;
	vec3_t	dir;
	vec3_t	start;
	vec3_t	end;
	int		dmg;
	trace_t	tr;

	if (deathmatch->value)
		dmg = 5;
	else
		dmg = 10;

	/*
	if (Q_stricmp(self->owner->client->pers.weapon->pickup_name, "raygun") != 0) {
		ent = NULL;
		while ((ent = findradius(ent, self->s.origin, 256)) != NULL)
		{
			if (ent == self)
				continue;

			if (ent == self->owner)
				continue;

			if (!ent->takedamage)
				continue;

			if (!(ent->svflags & SVF_MONSTER) && (!ent->client) && (strcmp(ent->classname, "misc_explobox") != 0))
				continue;

			VectorMA(ent->absmin, 0.5, ent->size, point);

			VectorSubtract(point, self->s.origin, dir);
			VectorNormalize(dir);

			ignore = self;
			VectorCopy(self->s.origin, start);
			VectorMA(start, 2048, dir, end);
			while (1)
			{
				tr = gi.trace(start, NULL, NULL, end, ignore, CONTENTS_SOLID | CONTENTS_MONSTER | CONTENTS_DEADMONSTER);

				if (!tr.ent)
					break;

				// hurt it if we can
				if ((tr.ent->takedamage) && !(tr.ent->flags & FL_IMMUNE_LASER) && (tr.ent != self->owner))
					//T_Damage (tr.ent, self, self->owner, dir, tr.endpos, vec3_origin, dmg, 1, DAMAGE_ENERGY, MOD_BFG_LASER);
					T_Damage(tr.ent, self, self->owner, dir, tr.endpos, vec3_origin, 0, 1, DAMAGE_ENERGY, MOD_BFG_LASER);

				// if we hit something that's not a monster or player we're done
				if (!(tr.ent->svflags & SVF_MONSTER) && (!tr.ent->client))
				{
					gi.WriteByte(svc_temp_entity);
					gi.WriteByte(TE_LASER_SPARKS);
					gi.WriteByte(4);
					gi.WritePosition(tr.endpos);
					gi.WriteDir(tr.plane.normal);
					gi.WriteByte(self->s.skinnum);
					gi.multicast(tr.endpos, MULTICAST_PVS);
					break;
				}

				ignore = tr.ent;
				VectorCopy(tr.endpos, start);

				vec3_t enemyPosition;
				VectorSubtract(self->s.origin, ent->s.origin, enemyPosition);
				float enemySpeed = VectorLength(ent->velocity) * 0.05;
				VectorScale(enemyPosition, enemySpeed, enemyPosition);
				VectorAdd(ent->velocity, enemyPosition, ent->velocity);
			}

			gi.WriteByte(svc_temp_entity);
			gi.WriteByte(TE_BFG_LASER);
			gi.WritePosition(self->s.origin);
			gi.WritePosition(tr.endpos);
			gi.multicast(self->s.origin, MULTICAST_PHS);
		}
	}
	*/

	self->nextthink = level.time + FRAMETIME;
}


void fire_bfg (edict_t *self, vec3_t start, vec3_t dir, int damage, int speed, float damage_radius)
{
	edict_t	*bfg;

	bfg = G_Spawn();
	VectorCopy (start, bfg->s.origin);
	VectorCopy (dir, bfg->movedir);
	vectoangles (dir, bfg->s.angles);
	VectorScale (dir, speed, bfg->velocity);
	bfg->movetype = MOVETYPE_FLYMISSILE;
	bfg->clipmask = MASK_SHOT;
	bfg->solid = SOLID_BBOX;
	bfg->s.effects |= EF_BFG | EF_ANIM_ALLFAST;
	VectorClear (bfg->mins);
	VectorClear (bfg->maxs);
	bfg->s.modelindex = gi.modelindex ("sprites/s_bfg1.sp2");
	bfg->owner = self;
	bfg->touch = bfg_touch;
	bfg->nextthink = level.time + 8000/speed;
	bfg->think = G_FreeEdict;
	bfg->radius_dmg = damage;
	bfg->dmg_radius = damage_radius;
	bfg->classname = "bfg blast";
	bfg->s.sound = gi.soundindex ("weapons/bfg__l1a.wav");

	bfg->think = bfg_think;
	bfg->nextthink = level.time + FRAMETIME;
	bfg->teammaster = bfg;
	bfg->teamchain = NULL;

	if (self->client)
		check_dodge (self, bfg->s.origin, dir, speed);

	gi.linkentity (bfg);

	exploded = 1;
}

/*
=================
fire_grapple
=================
*/
// custom claw machine function
	void ClawMachineGacha(edict_t *player)
	{
		float randNum = random();
		char *prize;

		if (randNum <= 0.8) {
			randNum = random();

			if (0.0 <= randNum < 0.2) {
				gi.AddCommandString("give candy_apple");
				prize = "You won a Candy Apple! Candy Apple added to inventory.";
			} 
			else if (0.2 <= randNum < 0.3) {
				gi.AddCommandString("give snow_cone");
				prize = "You won a Snow Cone! Snow Cone Collectable added to inventory.";
			}
			else if (0.3 <= randNum < 0.4) {;
				gi.AddCommandString("give balloon");
				prize = "You won a Balloon! Balloon added to inventory.";
			}
			else if (0.4 <= randNum < 0.5) {
				gi.AddCommandString("give popcorn");
				prize = "You won Popcorn! Popcorn added to inventory.";
			}
			else if (0.5 <= randNum < 0.6) {
				gi.AddCommandString("give disco_ball");
				prize = "You won a Disco Ball! Disco Ball automatically applied.";
			}
			else if (0.6 <= randNum < 0.7) {
				gi.AddCommandString("give egg");
				gi.AddCommandString("use egg");
				prize = "You won an Egg Flashbang! Egg Flashbang automatically applied.";
			}
			else if (0.7 <= randNum < 0.8) {
				gitem_t* item = FindItemByClassname("prop_confettipopper");

				if (item->tag == CONFETTI_ENABLE)
					prize = "You already won Cofetti Popper!";
				else {
					gi.AddCommandString("give confetti_popper");
					prize = "You won a Confetti Popper! Confetti Popper automatically applied.";
				}
			}
			else if (0.8 <= randNum <= 1.0) {
				gitem_t* item = FindItemByClassname("prop_chatty");

				if (item->tag == CHATTY_ENABLE)
					prize = "You already won Chatty Weapon!";
				else {
					gi.AddCommandString("give chatty_weapon");
					prize = "You won Chatty Weapon! Chatty Weapon automatically applied.";
				}
			}
		}
		else {
			randNum = random();
			
			if (randNum < 0.5)
				prize = "Claw strength too week! You didn't win any prize.";
			else
				prize = "Claw drops prize! Better luck next time!";
		}

		Prize_Indicator(player, prize);
	}

void CTFResetGrapple (edict_t *self)
{
	if (self->owner->client->ctf_grapple) {
		float volume = 1.0;
		gclient_t* cl;

		if (self->owner->client->silencer_shots)
			volume = 0.2;
		
		gi.sound(self->owner, CHAN_RELIABLE + CHAN_WEAPON, gi.soundindex("weapons/grapple/grreset.wav"), volume, ATTN_NORM, 0);
		cl = self->owner->client;
		cl->ctf_grapple = NULL;
		cl->ctf_grapplereleasetime = level.time;
		cl->ctf_grapplestate = CTF_GRAPPLE_STATE_FLY; // we're firing, not on hook
		cl->ps.pmove.pm_flags &= ~PMF_NO_PREDICTION;

		// player wins capsule based on timing
		if (cl->seconds == 1) 
			ClawMachineGacha(self->owner);
		else {
			float randNum = random();
			
			if (randNum < 0.5)
				Prize_Indicator(self->owner, "You miss!");
			else
				Prize_Indicator(self->owner, "You let go too early!");
		}

		G_FreeEdict(self);
	}
}

// custom grapple function
	void GrappleThink (edict_t *self)
	{
		if ((!self) || (!self->owner->client)) {
			gi.dprintf("NULL POINTER AT GRAPPLETHINK FUNCTION");
			return;
		}

		if (self->owner->client->seconds > 0) {
			self->owner->client->seconds -= 1;
		}
		else {
			CTFResetGrapple(self);
			return;
		}

		self->nextthink = level.time + 0.5;
	}

void CTFGrappleTouch(edict_t* self, edict_t* other, cplane_t* plane, csurface_t* surf)
{
	float volume = 1.0;

	if (other == self->owner)
		return;

	
	if (self->owner->client->ctf_grapplestate != CTF_GRAPPLE_STATE_FLY)
		return;


	if (surf && (surf->flags & SURF_SKY))
	{
		CTFResetGrapple(self);
		return;
	}

	VectorCopy(vec3_origin, self->velocity);

	PlayerNoise(self->owner, self->s.origin, PNOISE_IMPACT);

	if (other->takedamage) {
		T_Damage(other, self, self->owner, self->velocity, self->s.origin, plane->normal, self->dmg, 1, 0, MOD_BFG_LASER);
		CTFResetGrapple(self);
		return;
	}

	//self->owner->client->ctf_grapplestate = CTF_GRAPPLE_STATE_PULL; // we're on hook
	self->enemy = other;

	self->solid = SOLID_NOT;

	if (self->owner->client->silencer_shots)
		volume = 0.2;

	gi.sound(self->owner, CHAN_RELIABLE + CHAN_WEAPON, gi.soundindex("weapons/grapple/grpull.wav"), volume, ATTN_NORM, 0);
	gi.sound(self, CHAN_WEAPON, gi.soundindex("weapons/grapple/grhit.wav"), volume, ATTN_NORM, 0);

	gi.WriteByte(svc_temp_entity);
	gi.WriteByte(TE_SPARKS);
	gi.WritePosition(self->s.origin);
	if (!plane)
		gi.WriteDir(vec3_origin);
	else
		gi.WriteDir(plane->normal);
	gi.multicast(self->s.origin, MULTICAST_PVS);
}

void CTFFireGrapple(edict_t* self, vec3_t start, vec3_t dir, int damage, int speed, int effect)
{
	edict_t* grapple;
	trace_t	tr;

	VectorNormalize(dir);

	grapple = G_Spawn();
	VectorCopy(start, grapple->s.origin);
	VectorCopy(start, grapple->s.old_origin);
	vectoangles(dir, grapple->s.angles);
	VectorScale(dir, speed, grapple->velocity);
	grapple->movetype = MOVETYPE_FLYMISSILE;
	grapple->clipmask = MASK_SHOT;
	grapple->solid = SOLID_BBOX;
	grapple->s.effects |= effect;
	VectorClear(grapple->mins);
	VectorClear(grapple->maxs);
	grapple->s.modelindex = gi.modelindex("models/weapons/grapple/hook/tris.md2");
	//	grapple->s.sound = gi.soundindex ("misc/lasfly.wav");
	grapple->owner = self;
	grapple->touch = CTFGrappleTouch;

	// timer
		self->client->seconds = 5.0;
		grapple->nextthink = level.time + 0.2;
		grapple->think = GrappleThink;

	grapple->dmg = damage;
	self->client->ctf_grapple = grapple;
	self->client->ctf_grapplestate = CTF_GRAPPLE_STATE_FLY; // we're firing, not on hook
	gi.linkentity(grapple);

	tr = gi.trace(self->s.origin, NULL, NULL, grapple->s.origin, grapple, MASK_SHOT);
	if (tr.fraction < 1.0)
	{
		VectorMA(grapple->s.origin, -10, dir, grapple->s.origin);
		grapple->touch(grapple, tr.ent, NULL, NULL);
	}
}