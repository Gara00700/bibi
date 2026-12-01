#pragma once
// The puppies' side of the server connection (vps-api/pets.py): this
// keychain's puppy profile, visits, the proposal and its answer, and the
// shared puppy's care actions after the wedding.
//
// The photo sync task drives it after every album poll. The application talks
// to it with the LVGL lock held and gets answers through the bibi_pet_*
// callbacks, also with the LVGL lock held.

#include <cstdint>
#include "family.h"

// The PET line of the album (format 5).
struct PetStatus {
    int love;                                        // 0..4 hearts
    int partner_phase, partner_stage, partner_form;  // tama values of the partner's pet, -1 unknown
    uint32_t partner_genes;                          // 0 unknown
    char partner_name[32];                           // "" unknown
    uint32_t family;                                 // the couple's family, 0 before the wedding
    uint32_t actions;                                // how many care actions the server has for it
    uint32_t event;                                  // a notification for this keychain, 0 none
    char kind[12];                                   // visit, proposal, wedding, declined, gift, wave, team
    uint32_t arg;                                    // the visitor's or proposer's genes, the family
};

// Names from the NAMES line of GET pet/family, UTF-8.
struct FamilyNames {
    char pet[32], mother[32], father[32];
};

enum class PetRequest : uint8_t { none, visit, propose, answer_yes, answer_no, gift, wave, score };

// --- for the application, with the LVGL lock held
// The pet of this keychain; sent when it changes.
void pet_link_report(int phase, int stage, int form, int generation, uint32_t genes, const char *name);
// One request at a time; false while another one waits. arg: the pet's genes,
// the shop::Item of a gift or the bones caught in "Ловля".
bool pet_link_request(PetRequest request, uint32_t arg);
// Names the couple's pet (sent with the next poll).
void pet_link_name_family(const char *name);
void pet_link_seen(uint32_t event);
// Queues a care action of the shared puppy. False when the queue is full.
bool pet_link_act(const family::Pending &action);
// The queued actions the server has not confirmed yet, oldest first.
int pet_link_pending(family::Pending *out, int capacity);
// The family on this keychain and its last applied action.
void pet_link_family(uint32_t id, uint32_t applied);

// --- for the photo sync task, without the lock
bool pet_link_parse(const char *line, PetStatus &status);
// The PARTNER line after it.
bool pet_link_parse_partner(const char *line, PetStatus &status);
void pet_link_run(const PetStatus &status);

// --- implemented by the application, called with the LVGL lock held
void bibi_pet_status(const PetStatus &status);
// reply: the server's line, or nullptr when it could not be reached.
void bibi_pet_reply(PetRequest request, const char *reply);
void bibi_pet_actions(const family::Header &header, const FamilyNames &names, const family::Action *actions,
                      int count);
