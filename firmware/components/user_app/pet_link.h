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
    // Genes of the grandparents: the mother's mother and father, then the
    // father's; 0 when unknown.
    uint32_t ancestors[4];
};

enum class PetRequest : uint8_t { none, visit, propose, answer_yes, answer_no, gift, wave, score, mood, meet };

// --- for the application, with the LVGL lock held
// The pet of this keychain; sent when it changes.
void pet_link_report(int phase, int stage, int form, int generation, uint32_t genes, const char *name);
// One request at a time; false while another one waits. arg: the pet's genes,
// the shop::Item of a gift or the bones caught in "Ловля". For a proposal and its answer, mother and
// father are the genes of the parents of this keychain's pet, for the tree.
bool pet_link_request(PetRequest request, uint32_t arg, uint32_t mother = 0, uint32_t father = 0);
// Names the couple's pet (sent with the next poll).
void pet_link_name_family(const char *name);
void pet_link_seen(uint32_t event);
// Queues a care action of the shared puppy. False when the queue is full.
bool pet_link_act(const family::Pending &action);
// The queued actions the server has not confirmed yet, oldest first.
int pet_link_pending(family::Pending *out, int capacity);
// The family on this keychain and its last applied action.
void pet_link_family(uint32_t id, uint32_t applied);

// "Ловля" together, live: a task of its own asks the server about once a
// second. It waits up to a minute for the partner's keychain, then calls
// bibi_duel_go(); while playing it sends bibi_duel_score() and hands back the
// partner's score. pet_link_duel_stop() leaves (or ends) it.
void pet_link_duel_start();
void pet_link_duel_stop();
bool pet_link_duel_running();

// "Держу за руку": while the hand screen is open a task of its own tells the
// server about once a second whether a finger is on the heart, and hands back
// whether the partner holds too (bibi_hand_partner).
void pet_link_hand_start();
void pet_link_hand_set(bool holding);
void pet_link_hand_stop();
// A drawing for the partner's keychain (copied); sent with the next poll,
// then bibi_drawing_sent() tells how it went. False while one is waiting.
bool pet_link_send_drawing(const uint8_t *data, size_t size);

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
// The duel: both keychains joined, the first bone falls after delay_ms.
void bibi_duel_go(uint32_t seed, uint32_t delay_ms);
// Nobody joined within the minute, or the server is out of reach.
void bibi_duel_alone();
// This keychain's bones so far; done once its game is over.
int bibi_duel_score(bool &done);
void bibi_duel_partner(int caught, bool done);
void bibi_hand_partner(bool holding);
void bibi_drawing_sent(bool ok);
