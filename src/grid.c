#include<omp.h>
#include<grid.h>
#include<stdio.h>
#include<stdlib.h>
#include<stdbool.h>
#include<stdint.h>

size_t GRID_ERROR_CODE = NO_ERROR;

void grid_alloc(grid_t* grid) {
    if (grid == NULL) {
        GRID_ERROR_CODE = ALLOCATION_ERROR;
        return;
    }
    if (grid->X > 0 && grid->Y > SIZE_MAX / grid->X) {
        grid->data = NULL;
        GRID_ERROR_CODE = ALLOCATION_ERROR;
        return;
    }
    size_t grid_dims = grid->X * grid->Y;
    grid->data = calloc(grid_dims, sizeof(double));
    if (grid->data == NULL) 
        GRID_ERROR_CODE = ALLOCATION_ERROR;
}

void grid_dlloc(grid_t* grid) {
    if (grid->data == NULL) 
        return; 
    
    free(grid->data);    
    grid->data = NULL;
}

static double init_cell_value(grid_init_mode_t mode, size_t x, size_t y, size_t i, size_t j, double background, double hot_value) {
    switch (mode) {
    case GRID_INIT_HOT_CENTER: {
        size_t x_lo = x / 4, x_hi = x - x / 4;
        size_t y_lo = y / 4, y_hi = y - y / 4;
        if (i >= x_lo && i < x_hi && j >= y_lo && j < y_hi)
            return hot_value;
        return background;
    }
    case GRID_INIT_UNIFORM:
        return background;
    case GRID_INIT_DEFAULT:
    default:
        return (double)((i * j) % 39) * 2.5;
    }
}

void grid_init_mode(grid_t grid, grid_init_mode_t mode, const double *const boundary_value, double background, double hot_value) {
    if (grid.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return; 
    }

    bool has_boundary_value = boundary_value ? true : false;
    const double value = has_boundary_value ? *boundary_value : 0.0;
    
    for (size_t i = 0; i < grid.X; i++) {
        for (size_t j = 0; j < grid.Y; j++) {
            if (has_boundary_value && (i == 0 || j == 0 || i == grid.X - 1 || j == grid.Y - 1))
                grid_store(grid, i, j, value);
            else {
                double heat = init_cell_value(mode, grid.X, grid.Y, i, j, background, hot_value);
                grid_store(grid, i, j, heat);
            }
        }
    }
}

void grid_init(grid_t grid, const double *const boundary_value) {
    grid_init_mode(grid, GRID_INIT_DEFAULT, boundary_value, 0.0, 0.0);
}

// must be called in a parallel region
void grid_init_mode_parallel(grid_t grid, grid_init_mode_t mode, const double *const boundary_value, double background, double hot_value) {
    if (grid.data == NULL) {
        #pragma omp atomic write
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return; 
    }   

    bool has_boundary_value = boundary_value ? true : false;
    const double value = has_boundary_value ? *boundary_value : 0.0;

    #pragma omp for schedule(runtime) collapse(2)
    for (size_t i = 0; i < grid.X; i++) {
        for (size_t j = 0; j < grid.Y; j++) {
            if (has_boundary_value && (i == 0 || j == 0 || i == grid.X - 1 || j == grid.Y - 1))
                grid_store(grid, i, j, value);
            else {
                double heat = init_cell_value(mode, grid.X, grid.Y, i, j, background, hot_value);
                grid_store(grid, i, j, heat);
            }
        }
    }
}

// must be called in a parallel region
void grid_init_parallel(grid_t grid, const double *const boundary_value) {
    grid_init_mode_parallel(grid, GRID_INIT_DEFAULT, boundary_value, 0.0, 0.0);
}

void grid_copy(const grid_t a, grid_t b) {
    if (a.data == NULL || b.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return;
    }

    if (a.X != b.X || a.Y != b.Y) {
        GRID_ERROR_CODE = DIMENSIONAL_MISMATCH;
        return;
    }

    for(size_t i = 0; i < a.X; i++) {
        for(size_t j = 0; j < a.Y; j++) {
            double p = grid_fetch(a, i, j);
            grid_store(b, i, j, p);
        }
    }
}

void grid_copy_parallel(const grid_t a, grid_t b) {
    if (a.data == NULL || b.data == NULL) {
        #pragma omp atomic write
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return;
    }

    if (a.X != b.X || a.Y != b.Y) {
        #pragma omp atomic write
        GRID_ERROR_CODE = DIMENSIONAL_MISMATCH;
        return;
    }

    #pragma omp for schedule(static) collapse(2) 
    for(size_t i = 0; i < a.X; i++) {
        for(size_t j = 0; j < a.Y; j++) {
            double p = grid_fetch(a, i, j);
            grid_store(b, i, j, p);
        }
    }
}

double grid_fetch(const grid_t grid, size_t i, size_t j) {
    if (i >= grid.X || j >= grid.Y) {
        #pragma omp atomic write
        GRID_ERROR_CODE = OUT_OF_BOUNDS;
        return 0.0;    
    }

    size_t index = i * grid.Y + j;
    return grid.data[index];
}

void grid_store(grid_t grid, size_t i, size_t j, double value) {
    if (i >= grid.X || j >= grid.Y) {
        #pragma omp atomic write
        GRID_ERROR_CODE = OUT_OF_BOUNDS;
        return;    
    }
        
    size_t index = i * grid.Y + j;
    grid.data[index] = value;
}

void grid_fetch_file(grid_t *grid, const char *const file) {
    if (grid->data != NULL) {
        GRID_ERROR_CODE = GRID_NOT_EMPTY;
        return;
    }

    FILE *fp = fopen(file, "rb");
    
    if (fp == NULL) {
        GRID_ERROR_CODE = FILE_OPEN_ERROR;
        return;
    }

    // read metadata
    if (fread(&grid->X, sizeof(size_t), 1, fp) != 1 ||
        fread(&grid->Y, sizeof(size_t), 1, fp) != 1) {
        GRID_ERROR_CODE = FILE_READ_ERROR;
        fclose(fp);
        return;
    }

    grid_alloc(grid);
    if (grid->data == NULL) {
        fclose(fp);
        return;
    }

    size_t grid_size = grid->X * grid->Y;
    size_t read = fread(grid->data, sizeof(double), grid_size, fp);
    
    if (read != grid_size) {
        GRID_ERROR_CODE = FILE_READ_ERROR;
        free(grid->data);
        grid->data = NULL;
        fclose(fp);
        return;
    }

    if (fclose(fp) != 0)
        GRID_ERROR_CODE = FILE_READ_ERROR;
}

void grid_store_file(const grid_t grid, const char *const file) {
    if (grid.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return;
    }

    FILE *fp = fopen(file, "wb");
    
    if (fp == NULL) {
        GRID_ERROR_CODE = FILE_OPEN_ERROR;
        return;
    }

    // write metadata
    if (fwrite(&grid.X, sizeof(size_t), 1, fp) != 1 ||
        fwrite(&grid.Y, sizeof(size_t), 1, fp) != 1) {
        GRID_ERROR_CODE = FILE_WRITE_ERROR;
        fclose(fp);
        return;
    }

    size_t grid_size = grid.X * grid.Y;
    size_t written = fwrite(grid.data, sizeof(double), grid_size, fp);
    
    if (written != grid_size) {
        GRID_ERROR_CODE = FILE_WRITE_ERROR;
        fclose(fp);
        return;
    }

    if (fclose(fp) != 0)
        GRID_ERROR_CODE = FILE_WRITE_ERROR;
}

void grid_show(const grid_t grid) {
    if (grid.data == NULL) {
        GRID_ERROR_CODE = NOT_ALLOCATED;
        return;
    }

    for(size_t i = 0; i < grid.X; i++) {
        printf("[");
        for(size_t j = 0; j < grid.Y; j++) {
            size_t index = i * grid.Y + j;
            if (j == grid.Y - 1)
                printf("%5.2f", grid.data[index]);
            else 
                printf("%5.2f, ", grid.data[index]);
        }
        if (i == grid.X - 1) printf("]\n");
        else printf("],\n");
    }
}

void grid_error(char *str, size_t size, const size_t error) {
    if (!str) return;
    switch (error) {
    case ALLOCATION_ERROR:
        snprintf(str, size, "Grid: Memory Allocation Error");
        break;

    case NOT_ALLOCATED:
        snprintf(str, size, "Grid: Not Allocated");
        break;

    case OUT_OF_BOUNDS:
        snprintf(str, size, "Grid: Out of Bounds");
        break;

    case DIMENSIONAL_MISMATCH:
        snprintf(str, size, "Grid: Dimensional Mismatch");
        break;

    case FILE_OPEN_ERROR:
        snprintf(str, size, "Grid: File Open Error");
        break;

    case FILE_READ_ERROR:
        snprintf(str, size, "Grid: File Read Error");
        break;

    case FILE_WRITE_ERROR:
        snprintf(str, size, "Grid: File Write Error");
        break;

    case GRID_NOT_EMPTY:
        snprintf(str, size, "Grid: Not Empty");
        break;

    default:
        snprintf(str, size, "Grid: No Errors");
        break;
    }
}