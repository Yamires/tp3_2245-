#pragma clang diagnostic push
#pragma ide diagnostic ignored "OCUnusedGlobalDeclarationInspection"
#pragma ide diagnostic ignored "hicpp-signed-bitwise"
#pragma ide diagnostic ignored "readability-non-const-parameter"

#include "main.h"

uint8_t ilog2(uint32_t n) {
    uint8_t i = 0;
    while ((n >>= 1U) != 0)
        i++;
    return i;
}

//--------------------------------------------------------------------------------------------------------
//                                           DEBUT DU CODE
//--------------------------------------------------------------------------------------------------------

/**
 * Exercice 1
 *
 * Prend cluster et retourne son addresse en secteur dans l'archive
 * @param cluster le cluster à convertir en LBA (logical block address)
 * @param block le block de paramètre du BIOS
 * @param first_data_sector le premier secteur de données, donnée par la formule dans le document
 * @return le LBA
 */
uint32_t cluster_to_logical_block_addr(uint32_t cluster, BPB *block, uint32_t first_data_sector) {
    return first_data_sector + (cluster - 2) * block->BPB_SectorPerCluster;
}

/**
 * Exercice 2
 *
 * Va chercher une valeur dans la cluster chain
 * @param cluster le cluster qu'on veut aller lire
 * @param block le block de paramètre du système de fichier
 * @param value un pointeur ou on retourne la valeur
 * @param archive le fichier de l'archive
 * @return un src d'erreur
 */
error_code get_cluster_chain_value(uint32_t cluster, BPB *block, uint32_t *value, FILE *archive) {
    if (!block || !value || !archive) return GENERAL_ERR;
    uint32_t rsvd_sec_cnt = as_uint16(block->BPB_RsvdSectorCnt);
    uint32_t bytes_per_sec = as_uint16(block->BPB_BytesPerSector);

    uint32_t fat_offset = cluster * 4;
    uint32_t fat_sec_num = rsvd_sec_cnt + (fat_offset / bytes_per_sec);
    uint32_t fat_ent_offset = fat_offset % bytes_per_sec;

    if (fseek(archive, (long)fat_sec_num * bytes_per_sec + fat_ent_offset, SEEK_SET) != 0) return GENERAL_ERR;
    uint8_t buffer[4];
    if (fread(buffer, 4, 1, archive) != 1) return GENERAL_ERR;
    *value = as_uint32(buffer) & 0x0FFFFFFF;
    return NO_ERR;
}


/**
 * Exercice 3
 *
 * Vérifie si un descripteur de fichier FAT identifie bien fichier avec le nom name
 * @param entry le descripteur de fichier
 * @param name le nom de fichier
 * @return 0 ou 1 (faux ou vrai)
 */
bool check_name(FAT_entry *entry, char *name) {
    if (!entry || !name) return false;
    char fat_name[11];
    memset(fat_name, ' ', 11);

    char name_copy[256];
    strncpy(name_copy, name, 255);
    name_copy[255] = '\0';

    char *dot = strrchr(name_copy, '.');
    if (dot) {
        *dot = '\0';
        char *ext = dot + 1;
        for (int i = 0; i < 3 && ext[i]; i++) fat_name[8 + i] = (char)toupper((unsigned char)ext[i]);
    }

    for (int i = 0; i < 8 && name_copy[i]; i++) fat_name[i] = (char)toupper((unsigned char)name_copy[i]);

    return memcmp(entry->DIR_Name, fat_name, 11) == 0;
}

/**
 * Exercice 4
 *
 * Prend un path de la forme "/dossier/dossier2/fichier.ext et retourne la partie
 * correspondante à l'index passé. Le premier '/' est facultatif.
 * @param path l'index passé
 * @param level la partie à retourner (ici, 0 retournerait dossier)
 * @param output la sortie (la string)
 * @return -1 si les arguments sont incorrects, -2 si le path ne contient pas autant de niveaux
 * -3 si out of memory
 */
error_code split_up_path(uint8_t level, char *path, char **output) {
    if (!path) return -1;
    char *path_copy = strdup(path);
    if (!path_copy) return -3;

    char *saveptr;
    char *token = strtok_r(path_copy, "/", &saveptr);
    uint8_t current_level = 0;

    while (token != NULL) {
        if (current_level == level) {
            if (output) {
                *output = strdup(token);
                if (!*output) {
                    free(path_copy);
                    return -3;
                }
                for (int i = 0; (*output)[i]; i++) (*output)[i] = (char)toupper((unsigned char)(*output)[i]);
            }
            free(path_copy);
            return NO_ERR;
        }
        token = strtok_r(NULL, "/", &saveptr);
        current_level++;
    }

    free(path_copy);
    return -2;
}


/**
 * Exercice 5
 *
 * Lit le BIOS parameter block
 * @param archive fichier qui correspond à l'archive
 * @param block le block alloué
 * @return un src d'erreur
 */
error_code read_boot_block(BPB **block, FILE *archive) {
    if (!block || !archive) return GENERAL_ERR;
    *block = malloc(sizeof(BPB));
    if (!*block) return OUT_OF_MEM;
    fseek(archive, 0, SEEK_SET);
    if (fread(*block, sizeof(BPB), 1, archive) != 1) {
        free(*block);
        *block = NULL;
        return GENERAL_ERR;
    }
    return NO_ERR;
}

/**
 * Exercice 6
 *
 * Trouve un descripteur de fichier dans l'archive
 * @param archive le descripteur de fichier qui correspond à l'archive
 * @param path le chemin du fichier
 * @param entry l'entrée trouvée
 * @return un src d'erreur
 */
error_code find_file_descriptor(FILE *archive, BPB *block, char *path, FAT_entry **entry) {
    if (!archive || !block || !path || !entry) return GENERAL_ERR;

    uint32_t current_cluster = as_uint32(block->BPB_RootCluster);
    uint32_t bytes_per_sec = as_uint16(block->BPB_BytesPerSector);
    uint32_t sec_per_clus = block->BPB_SectorPerCluster;
    uint32_t bytes_per_clus = bytes_per_sec * sec_per_clus;

    uint32_t fat_sz = as_uint32(block->BPB_FATSz32);
    uint32_t rsvd_sec_cnt = as_uint16(block->BPB_RsvdSectorCnt);
    uint32_t num_fats = block->BPB_NumFATs;
    uint32_t first_data_sector = rsvd_sec_cnt + (num_fats * fat_sz);

    uint8_t level = 0;
    char *name = NULL;

    while (split_up_path(level, path, &name) == NO_ERR) {
        bool found = false;
        uint32_t cluster = current_cluster;

        while (cluster < 0x0FFFFFF8 && cluster >= 2) {
            uint32_t lba = cluster_to_logical_block_addr(cluster, block, first_data_sector);
            fseek(archive, (long)lba * bytes_per_sec, SEEK_SET);

            for (uint32_t i = 0; i < bytes_per_clus / sizeof(FAT_entry); i++) {
                FAT_entry temp_entry;
                if (fread(&temp_entry, sizeof(FAT_entry), 1, archive) != 1) break;

                if (temp_entry.DIR_Name[0] == 0x00) break;
                if (temp_entry.DIR_Name[0] == 0xE5) continue;
                if (temp_entry.DIR_Attr & 0x08) continue; // Volume ID

                if (check_name(&temp_entry, name)) {
                    error_code next_res = split_up_path(level + 1, path, NULL);
                    if (next_res == -2) {
                        // Last component
                        *entry = malloc(sizeof(FAT_entry));
                        if (!*entry) {
                            free(name);
                            return OUT_OF_MEM;
                        }
                        memcpy(*entry, &temp_entry, sizeof(FAT_entry));
                        free(name);
                        return NO_ERR;
                    } else if (next_res == NO_ERR) {
                        // Directory
                        if (temp_entry.DIR_Attr & 0x10) {
                            current_cluster = (as_uint16(temp_entry.DIR_FstClusterHI) << 16) | as_uint16(temp_entry.DIR_FstClusterLO);
                            found = true;
                            break;
                        } else {
                            free(name);
                            return RES_NOT_FOUND;
                        }
                    } else {
                        free(name);
                        return next_res;
                    }
                }
            }
            if (found) break;
            if (get_cluster_chain_value(cluster, block, &cluster, archive) != NO_ERR) break;
        }
        free(name);
        if (!found) return RES_NOT_FOUND;
        level++;
    }

    return RES_NOT_FOUND;
}

/**
 * Exercice 7
 *
 * Lit un fichier dans une archive FAT
 * @param entry l'entrée du fichier
 * @param buff le buffer ou écrire les données
 * @param max_len la longueur du buffer
 * @return un src d'erreur qui va contenir la longueur des donnés lues
 */
error_code
read_file(FILE *archive, BPB *block, FAT_entry *entry, void *buff, size_t max_len) {
    if (!archive || !block || !entry || !buff) return GENERAL_ERR;

    uint32_t file_size = as_uint32(entry->DIR_FileSize);
    uint32_t to_read = (file_size < (uint32_t)max_len) ? file_size : (uint32_t)max_len;
    uint32_t current_cluster = (as_uint16(entry->DIR_FstClusterHI) << 16) | as_uint16(entry->DIR_FstClusterLO);

    uint32_t bytes_per_sec = as_uint16(block->BPB_BytesPerSector);
    uint32_t sec_per_clus = block->BPB_SectorPerCluster;
    uint32_t bytes_per_clus = bytes_per_sec * sec_per_clus;

    uint32_t fat_sz = as_uint32(block->BPB_FATSz32);
    uint32_t rsvd_sec_cnt = as_uint16(block->BPB_RsvdSectorCnt);
    uint32_t num_fats = block->BPB_NumFATs;
    uint32_t first_data_sector = rsvd_sec_cnt + (num_fats * fat_sz);

    uint32_t total_read = 0;
    while (total_read < to_read && current_cluster < 0x0FFFFFF8 && current_cluster >= 2) {
        uint32_t lba = cluster_to_logical_block_addr(current_cluster, block, first_data_sector);
        fseek(archive, (long)lba * bytes_per_sec, SEEK_SET);

        uint32_t remaining = to_read - total_read;
        uint32_t chunk = (remaining < bytes_per_clus) ? remaining : bytes_per_clus;

        if (fread((uint8_t *)buff + total_read, chunk, 1, archive) != 1) break;
        total_read += chunk;

        if (get_cluster_chain_value(current_cluster, block, &current_cluster, archive) != NO_ERR) break;
    }
    return (error_code)total_read;
}
