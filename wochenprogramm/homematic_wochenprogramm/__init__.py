"""Wochenprogramme der Homematic-IP-Raeume lesen und schreiben.

Nutzt die Verbindung der vorhandenen Integration homematicip_cloud.
"""

import calendar

import voluptuous as vol

from homeassistant.core import HomeAssistant, ServiceCall, SupportsResponse
from homeassistant.exceptions import HomeAssistantError, ServiceValidationError
from homeassistant.helpers import config_validation as cv
from homematicip.group import (
    HeatingCoolingPeriod,
    HeatingCoolingProfileDay,
    HeatingGroup,
)

DOMAIN = "homematic_wochenprogramm"
TAGE = [t.upper() for t in calendar.day_name]
CONFIG_SCHEMA = vol.Schema({DOMAIN: vol.Any(None, {})}, extra=vol.ALLOW_EXTRA)

UHRZEIT = cv.matches_regex(r"^([01]\d|2[0-3]):[0-5]\d$|^24:00$")
TEMPERATUR = vol.All(vol.Coerce(float), vol.Range(min=5, max=26))
TAG = vol.Schema(
    {
        vol.Required("sonst"): TEMPERATUR,
        vol.Optional("zeiten", default=[]): [
            {
                vol.Required("von"): UHRZEIT,
                vol.Required("bis"): UHRZEIT,
                vol.Required("grad"): TEMPERATUR,
            }
        ],
    }
)
LESEN = vol.Schema({vol.Required("raum"): cv.string})
SETZEN = vol.Schema(
    {
        vol.Required("raum"): cv.string,
        vol.Required("profil"): cv.string,
        vol.Required("tage"): {vol.In(TAGE): TAG},
    }
)


async def async_setup(hass: HomeAssistant, config: dict) -> bool:
    def finde_raum(name: str) -> HeatingGroup:
        raeume = [
            g
            for e in hass.config_entries.async_loaded_entries("homematicip_cloud")
            for g in e.runtime_data.home.groups
            if isinstance(g, HeatingGroup)
        ]
        for g in raeume:
            if g.label == name:
                return g
        raise ServiceValidationError(
            f"Raum {name} nicht gefunden, vorhanden: {[g.label for g in raeume]}"
        )

    def als_dict(profil) -> dict:
        return {
            TAGE[i]: {
                "sonst": tag.baseValue,
                "zeiten": [
                    {"von": p.starttime, "bis": p.endtime, "grad": p.value}
                    for p in tag.periods
                ],
            }
            for i, tag in profil.profileDays.items()
        }

    async def lesen(call: ServiceCall) -> dict:
        raum = finde_raum(call.data["raum"])
        profile = {}
        for p in raum.profiles:
            if not p.enabled:
                continue
            await p.get_details_async()
            profile[p.index] = {"name": p.name, "typ": p.type, "tage": als_dict(p)}
        return {
            "modus": str(raum.controlMode),
            "aktiv": raum.activeProfile.index if raum.activeProfile else None,
            "profile": profile,
        }

    async def setzen(call: ServiceCall) -> dict:
        raum = finde_raum(call.data["raum"])
        profil = next((p for p in raum.profiles if p.index == call.data["profil"]), None)
        if profil is None:
            raise ServiceValidationError(
                f"Profil fehlt, vorhanden: {[p.index for p in raum.profiles]}"
            )
        await profil.get_details_async()
        for name, neu in call.data["tage"].items():
            tag = HeatingCoolingProfileDay(profil._connection)
            tag.baseValue = neu["sonst"]
            tag.periods = []
            for z in sorted(neu["zeiten"], key=lambda z: z["von"]):
                if z["von"] >= z["bis"] or (
                    tag.periods and z["von"] < tag.periods[-1].endtime
                ):
                    raise ServiceValidationError(f"{name}: Zeiten passen nicht: {z}")
                p = HeatingCoolingPeriod(profil._connection)
                p.starttime, p.endtime, p.value = z["von"], z["bis"], z["grad"]
                tag.periods.append(p)
            profil.profileDays[TAGE.index(name)] = tag
        ergebnis = await profil.update_profile_async()
        if not ergebnis.success:
            raise HomeAssistantError(
                f"Homematic lehnt ab: {ergebnis.status} {ergebnis.text}"
            )
        await profil.get_details_async()
        return {"tage": als_dict(profil)}

    hass.services.async_register(
        DOMAIN, "lesen", lesen, LESEN, supports_response=SupportsResponse.ONLY
    )
    hass.services.async_register(
        DOMAIN, "setzen", setzen, SETZEN, supports_response=SupportsResponse.OPTIONAL
    )
    return True
